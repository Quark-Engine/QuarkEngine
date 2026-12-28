#include "editor/editor.h"
#include "scripting/script_builder.h"
#include "scripting/script_engine.h"

#include "editor/editor_assets.h"
#include "editor/editor_entity_clipboard.h"
#include "editor/editor_entity_commands.h"
#include "editor/editor_prefab_stage.h"
#include "editor/editor_scene_file.h"
#include "editor/editor_utils.h"
#include "editor/editor_viewers.h"
#include "project.h"
#include "language_manager.h"
#include "tex.h"
#include "imgui.h"
#include "editor/editor_preferences.h"
#include "application_plugin_bridge.h"
#include "engine/bundled_devkit.h"
#include "engine/canvas_system.h"
#include "engine/directory_scanner.h"
#include "engine/scene_document.h"
#include "engine/scene_runtime.h"
#include "plugins/plugin_manager.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <exception>
#include <filesystem>
#include <future>
#include <string>
#include <utility>
namespace fs = std::filesystem;

namespace
{
    void PushHistory(std::stack<quark::SSceneSnapshot>& stack, quark::SSceneSnapshot snapshot, int historyLimit)
    {
        stack.push(std::move(snapshot));
        while (stack.size() > static_cast<size_t>(historyLimit))
        {
            stack.pop();
        }
    }

    bool RestoreSnapshot(CScene& scene, const quark::SParsedSceneDocument& document,
                         const quark::SSceneSnapshot& snapshot, CAssetLibrary& assets, CLightRegistry& lights,
                         const CComponentFactoryRegistry& factories,
                         const std::vector<std::optional<SEditableMeshBuildData>>& vGeometry)
    {
        CScene previousScene;
        previousScene.m_vEntities = std::move(scene.m_vEntities);
        try
        {
            if (!quark::CSceneDocument::Deserialize(document, scene, factories))
            {
                scene.m_vEntities = std::move(previousScene.m_vEntities);
                return false;
            }
        }
        catch (const std::exception& exception)
        {
            TraceLog(LogLevel::Error, "EDITOR",
                     TextFormat("Failed to deserialize scene snapshot: %s", exception.what()));
            scene.m_vEntities = std::move(previousScene.m_vEntities);
            return false;
        }

        scene.m_Selected = snapshot.m_Selected;
        scene.m_vSelectedEntities = snapshot.m_vSelectedEntities;
        quark::CSceneRuntime::RestoreSceneEntityModels(scene, assets, &previousScene, &vGeometry);
        quark::CSceneRuntime::ResetSceneLightRuntime(scene, lights);
        return true;
    }
} // anonymous

CEditor::CEditor()
{
    m_Assets.SetTextMesh(m_Text);
    m_Assets.SetTaskPool(m_CpuTaskPool);
}

namespace
{
    SScriptWatchResult ScanScriptFiles(const std::string& projectPath)
    {
        SScriptWatchResult result;
        result.m_ProjectPath = projectPath;
        for (const quark::SScannedEntry& entry :
             quark::CDirectoryScanner::Scan(std::filesystem::path(projectPath) / "resources"))
        {
            std::string extension = entry.m_Path.extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                           [](unsigned char character)
                           {
                               return static_cast<char>(std::tolower(character));
                           });
            if (entry.m_IsDirectory || (extension != ".hpp" && extension != ".h" && extension != ".cpp"))
            {
                continue;
            }
            result.m_HasSources = result.m_HasSources || extension == ".cpp";
            result.m_FileTimes[entry.m_RelativePath] = entry.m_WriteTime;
        }
        return result;
    }
} // anonymous

CEditor::~CEditor() = default;

void CEditor::Unload()
{
    if (m_IsPlaying)
    {
        m_IsPlaying = false;
        m_IsPaused = false;
        m_StepFrameRequested = false;
        quark::script::CScriptEngine::Get().StopPlay(m_Scene);
    }

    m_IsPlaying = false;
    m_PendingPlayRestore = false;
    m_GameViewActive = false;
    m_SelectGameTab = false;
    m_PlayModeSnapshot.reset();
    m_PrefabStage = SPrefabStageState{};
    if (m_HistoryRestoreFuture.valid())
    {
        m_HistoryRestoreFuture.wait();
        m_HistoryRestoreFuture = {};
    }
    if (m_ScriptWatchFuture.valid())
    {
        m_ScriptWatchFuture.wait();
        m_ScriptWatchFuture = {};
    }
    if (m_ScriptHotReloadFuture.valid())
    {
        m_ScriptHotReloadFuture.wait();
        m_ScriptHotReloadFuture = {};
        m_ScriptHotReloadInProgress = false;
        m_ScriptHotReloadPending = false;
    }
    m_PendingHistorySnapshot.reset();
    m_PendingCurrentSnapshot.reset();
    m_PendingParsedSceneDocument.reset();
    m_vPendingGeometryFutures.clear();
    m_vPendingGeometryResults.clear();
    m_PluginCommandActive = false;
    m_Scene.ReleaseResources();
    m_Ui.Unload();
    CleanupAssetsUi(*this);
    m_Textures.Unload();
    m_Previews.Unload();
    m_Assets.Unload();
    m_Text.Unload();

    while (!m_RedoStack.empty())
    {
        m_RedoStack.pop();
    }
    while (!m_UndoStack.empty())
    {
        m_UndoStack.pop();
    }
}

void CEditor::SaveState()
{
    if (m_IsPlaying || IsHistoryRestorePending())
    {
        return;
    }
    m_SceneDirty = true;
    const quark::SSceneSnapshot* pTop = m_UndoStack.empty() ? nullptr : &m_UndoStack.top();
    const bool changesKnown = pTop && pTop->m_Revision == m_UndoChangedBase;
    quark::SSceneSnapshot snapshot =
        quark::CSceneDocument::CaptureSnapshot(m_Scene, pTop, changesKnown ? &m_UndoChangedIds : nullptr);
    if (!pTop || !pTop->HasSameContent(snapshot))
    {
        PushHistory(m_UndoStack, std::move(snapshot), m_Preferences.m_UndoHistoryLimit);
        while (!m_RedoStack.empty())
        {
            m_RedoStack.pop();
        }
    }
    m_UndoChangedIds.clear();
    m_UndoChangedBase = m_UndoScopeActive ? m_UndoStack.top().m_Revision : 0;
    m_UndoChangedIds.insert(m_vUndoScopeIds.begin(), m_vUndoScopeIds.end());
}

void CEditor::SaveSelectionState()
{
    std::vector<int> vIndices = m_Scene.m_vSelectedEntities;
    vIndices.push_back(m_Scene.m_Selected);
    SaveStateFor(vIndices);
}

void CEditor::SaveStateFor(const std::vector<int>& vEntityIndices)
{
    std::vector<int> vOuterIds = std::move(m_vUndoScopeIds);
    const bool outerActive = m_UndoScopeActive;
    BeginUndoScope(vEntityIndices);
    SaveState();
    m_vUndoScopeIds = std::move(vOuterIds);
    m_UndoScopeActive = outerActive;
}

void CEditor::BeginUndoScope(const std::vector<int>& vEntityIndices)
{
    const SSceneHierarchyScope hierarchyScope(m_Scene);
    std::vector<int> vIndices = vEntityIndices;
    std::vector<bool> vVisited(m_Scene.m_vEntities.size(), false);
    m_vUndoScopeIds.clear();
    while (!vIndices.empty())
    {
        const int index = vIndices.back();
        vIndices.pop_back();
        if (index < 0 || index >= static_cast<int>(m_Scene.m_vEntities.size()) || vVisited[static_cast<size_t>(index)])
        {
            continue;
        }
        vVisited[static_cast<size_t>(index)] = true;
        m_vUndoScopeIds.push_back(m_Scene.m_vEntities[static_cast<size_t>(index)].m_Id);
        const std::vector<int>& vChildren = m_Scene.GetChildrenIndices(index);
        vIndices.insert(vIndices.end(), vChildren.begin(), vChildren.end());
    }
    m_UndoScopeActive = true;
}

void CEditor::BeginSelectionUndoScope()
{
    std::vector<int> vIndices = m_Scene.m_vSelectedEntities;
    vIndices.push_back(m_Scene.m_Selected);
    BeginUndoScope(vIndices);
}

void CEditor::EndUndoScope()
{
    m_vUndoScopeIds.clear();
    m_UndoScopeActive = false;
}

void CEditor::BeginPluginCommand(const char* pDescription)
{
    (void)pDescription;
    if (m_PluginCommandActive)
    {
        return;
    }
    const bool scopeActive = m_UndoScopeActive;
    m_UndoScopeActive = false;
    SaveState();
    m_UndoScopeActive = scopeActive;
    m_PluginCommandActive = true;
}

void CEditor::EndPluginCommand()
{
    m_PluginCommandActive = false;
}

void CEditor::SetStatusMessage(const char* pMessage)
{
    m_StatusMessage = pMessage ? pMessage : "";
    m_StatusMessage = m_StatusMessage.substr(0, m_StatusMessage.find_first_of("\r\n"));
}

void CEditor::RequestSceneRedraw()
{
    m_SceneRedrawRequested = true;
}

bool CEditor::IsHistoryRestorePending() const
{
    return m_PendingHistorySnapshot.has_value();
}

bool CEditor::BeginPlayMode()
{
    return StartPlayMode(false);
}

bool CEditor::StartPlayMode(bool scriptsReady)
{
    if (m_IsPlaying || IsHistoryRestorePending() || m_PlayModeSnapshot.has_value())
    {
        return false;
    }
    if (CPrefabStage::IsActive(*this))
    {
        SetStatusMessage(CLanguageManager::Get().Word("prefab_mode_play_blocked"));
        return false;
    }

    quark::script::CScriptEngine& scriptEngine = quark::script::CScriptEngine::Get();
    if (!scriptsReady && m_ScriptBuildError.empty() && !m_ScriptHotReloadInProgress && !m_BuildInProgress &&
        scriptEngine.NeedsScriptBuild(m_ProjectPath))
    {
        m_ScriptHotReloadPending = true;
    }
    if (m_ScriptHotReloadInProgress || m_ScriptHotReloadPending)
    {
        m_PendingPlayStart = true;
        SetStatusMessage(CLanguageManager::Get().Word("rebuilding_scripts"));
        return false;
    }

    if (m_BuildInProgress)
    {
        m_PendingPlayStart = true;
        SetStatusMessage(CLanguageManager::Get().Word("building_game"));
        return false;
    }

    m_Ui.m_AnimatorPreview.Stop(*this);
    m_Ui.m_AnimationUndo.Flush(*this);
    m_PlayModeSnapshot = quark::CSceneDocument::CaptureSnapshot(m_Scene);
    if (m_Preferences.m_ConsoleClearOnPlay)
    {
        scriptEngine.GetLog().Clear();
    }
    if (!m_ScriptBuildError.empty())
    {
        scriptEngine.LogBuildErrors("The scripts are not running because their build failed", m_ScriptBuildError);
    }
    scriptEngine.SetScriptLoadMode(m_ScriptBuildError.empty() ? quark::script::EScriptLoadMode::USE_EXISTING
                                                              : quark::script::EScriptLoadMode::NONE);
    m_IsPlaying = true;
    m_StepFrameRequested = false;
    m_GameViewActive = true;
    m_ShowGameView = true;
    m_SelectGameTab = true;
    m_Ui.m_GameView.SetMaximized(m_Preferences.m_GameMaximizeOnPlay);
    CProjectService::LoadBuildSettings(m_ProjectPath, m_BuildSettings);
    quark::script::CScriptEngine::Get().SetPhysicsSettings(m_BuildSettings.m_Gravity, m_BuildSettings.m_FixedTimestep);
    quark::script::CScriptEngine::Get().SetPhysicsLayers(m_BuildSettings.m_PhysicsLayers);
    CProjectService::ApplyAssetSettings(m_BuildSettings.m_Mode, m_BuildSettings.m_SortingLayers);
    quark::script::CScriptEngine::Get().SetInputActions(m_BuildSettings.m_vInputActions);
    quark::script::CScriptEngine::Get().SetViewportHovered(true);
    quark::script::CScriptEngine::Get().SetRuntimeHost(false, "");
    quark::script::CScriptEngine::Get().SetDisplaySettings(
        m_Preferences.m_LimitFps ? m_Preferences.ResolveTargetFps() : 0, m_Preferences.m_VsyncEnabled);
    const std::string activeScenePath =
        m_ActiveScenePath.empty() ? CProjectService::GetActiveScenePath(m_ProjectPath) : m_ActiveScenePath.string();
    quark::script::CScriptEngine::Get().StartPlay(
        m_Scene, m_ProjectPath, nullptr, activeScenePath,
        [this](CScene& loadedScene)
        {
            quark::CSceneRuntime::ResetSceneLightRuntime(loadedScene, m_Lights);
            quark::script::CScriptEngine::Get().SetCursorLocked(!quark::ui::CCanvasSystem::HasActiveUi(loadedScene));
            RequestSceneRedraw();
        },
        [this](CEntity& entity)
        {
            quark::CSceneRuntime::RestoreEntityModel(entity, m_Assets);
        });
    quark::script::CScriptEngine::Get().SetCursorLocked(!quark::ui::CCanvasSystem::HasActiveUi(m_Scene));
    return true;
}

bool CEditor::OpenScene(const std::filesystem::path& scenePath)
{
    if (scenePath.empty() || IsHistoryRestorePending())
    {
        return false;
    }
    if (CPrefabStage::IsActive(*this) && !CPrefabStage::Close(*this, m_SceneDirty))
    {
        return false;
    }

    if (m_IsPlaying)
    {
        m_IsPlaying = false;
        m_IsPaused = false;
        m_StepFrameRequested = false;
        quark::script::CScriptEngine::Get().StopPlay(m_Scene);
        m_GameViewActive = false;
        m_PlayModeSnapshot.reset();
    }

    std::filesystem::path resolvedPath = scenePath;
    if (resolvedPath.is_relative() && !m_ProjectPath.empty())
    {
        resolvedPath = std::filesystem::path(m_ProjectPath) / resolvedPath;
    }

    if (!CProjectService::LoadSceneFile(m_ProjectPath, resolvedPath.string(), m_Scene, m_Assets, m_Lights,
                                        m_ComponentFactories))
    {
        SetStatusMessage("Failed to open scene");
        return false;
    }

    m_Scene2DFramePending = true;
    m_Scene2DFramedSize = { 0.0f, 0.0f };
    while (!m_UndoStack.empty())
    {
        m_UndoStack.pop();
    }
    while (!m_RedoStack.empty())
    {
        m_RedoStack.pop();
    }

    m_ActiveScenePath = std::filesystem::absolute(resolvedPath);
    m_SceneDirty = false;
    RequestSceneRedraw();
    DispatchPluginEvent(PLUGIN_EVENT_SCENE_LOADED);
    SetStatusMessage(TextFormat("Opened scene: %s", m_ActiveScenePath.filename().string().c_str()));
    return true;
}

bool CEditor::CreateNewScene(const std::filesystem::path& scenePath, bool openAfterCreate)
{
    if (scenePath.empty())
    {
        return false;
    }

    std::filesystem::path targetPath = scenePath;
    if (targetPath.is_relative() && !m_ProjectPath.empty())
    {
        targetPath = std::filesystem::path(m_ProjectPath) / targetPath;
    }
    if (targetPath.extension() != ".json")
    {
        targetPath.replace_extension(".json");
    }

    if (!CProjectService::CreateEmptySceneFile(targetPath.string(), m_BuildSettings.m_Mode))
    {
        SetStatusMessage("Failed to create scene");
        return false;
    }

    m_Assets.RequestRefresh(m_ProjectPath);
    m_Ui.m_AssetBrowser.m_AssetListCacheDirty = true;

    if (openAfterCreate)
    {
        return OpenScene(targetPath);
    }

    SetStatusMessage(TextFormat("Created scene: %s", targetPath.filename().string().c_str()));
    return true;
}

bool CEditor::SaveActiveScene()
{
    m_Ui.m_AnimatorPreview.Stop(*this);
    m_Ui.m_AnimationUndo.Flush(*this);
    if (CPrefabStage::IsActive(*this))
    {
        return CPrefabStage::Save(*this);
    }
    std::filesystem::path savePath = m_ActiveScenePath;
    if (savePath.empty())
    {
        savePath = std::filesystem::path(CProjectService::GetActiveScenePath(m_ProjectPath));
    }
    if (savePath.empty())
    {
        CProjectService::Save(m_ProjectPath, m_Scene);
        m_SceneDirty = false;
        DispatchPluginEvent(PLUGIN_EVENT_SCENE_SAVED);
        return true;
    }

    if (!CProjectService::SaveSceneDocument(savePath.string(), m_Scene))
    {
        SetStatusMessage("Failed to save scene");
        return false;
    }

    m_ActiveScenePath = std::filesystem::absolute(savePath);
    m_SceneDirty = false;
    DispatchPluginEvent(PLUGIN_EVENT_SCENE_SAVED);
    SetStatusMessage(TextFormat("Saved scene: %s", m_ActiveScenePath.filename().string().c_str()));
    return true;
}

bool CEditor::IsGameViewMaximized() const
{
    return m_IsPlaying && m_Ui.m_GameView.IsMaximized();
}

bool CEditor::StopPlayMode()
{
    if (IsHistoryRestorePending())
    {
        return false;
    }

    if (m_IsPlaying)
    {
        m_IsPlaying = false;
        m_IsPaused = false;
        m_StepFrameRequested = false;
        quark::script::CScriptEngine::Get().StopPlay(m_Scene);
        m_GameViewActive = false;
    }

    if (!m_PlayModeSnapshot.has_value())
    {
        return true;
    }

    StartSnapshotRestore(*m_PlayModeSnapshot, true);
    return IsHistoryRestorePending();
}

void CEditor::StartHistoryRestore(bool undo)
{
    if (IsHistoryRestorePending())
    {
        return;
    }

    std::stack<quark::SSceneSnapshot>& source = undo ? m_UndoStack : m_RedoStack;
    if (source.empty())
    {
        return;
    }

    m_PendingHistoryIsUndo = undo;
    StartSnapshotRestore(source.top(), false);
}

void CEditor::StartSnapshotRestore(const quark::SSceneSnapshot& snapshot, bool playRestore)
{
    if (IsHistoryRestorePending())
    {
        return;
    }

    m_PendingHistorySnapshot = snapshot;
    m_PendingCurrentSnapshot = playRestore
        ? std::nullopt
        : std::optional<quark::SSceneSnapshot>(quark::CSceneDocument::CaptureSnapshot(m_Scene, &snapshot));
    m_PendingPlayRestore = playRestore;
    const std::string document = snapshot.Document();
    m_StatusMessage = playRestore ? "Restoring scene after Play..."
                                  : (m_PendingHistoryIsUndo ? "Undo in progress..." : "Redo in progress...");
    try
    {
        m_HistoryRestoreFuture = m_CpuTaskPool.Submit(playRestore ? "Parse scene snapshot for Play restore"
                                                                  : "Parse scene snapshot for Undo/Redo",
                                                      [document]()
                                                      {
                                                          return quark::CSceneDocument::Parse(document);
                                                      });
    }
    catch (const std::exception& exception)
    {
        m_StatusMessage = playRestore ? "Play restore failed to start background parsing"
                                      : "Undo/Redo failed to start background parsing";
        TraceLog(LogLevel::Error, "EDITOR", TextFormat("%s: %s", m_StatusMessage.c_str(), exception.what()));
        m_PendingHistorySnapshot.reset();
        m_PendingCurrentSnapshot.reset();
        m_PendingPlayRestore = false;
    }
}

void CEditor::PollHistoryRestore()
{
    if (!IsHistoryRestorePending())
    {
        return;
    }

    const auto clearPendingRestore = [this]()
    {
        m_PendingHistorySnapshot.reset();
        m_PendingCurrentSnapshot.reset();
        m_PendingParsedSceneDocument.reset();
        m_vPendingGeometryFutures.clear();
        m_vPendingGeometryResults.clear();
        m_PendingPlayRestore = false;
    };

    if (m_HistoryRestoreFuture.valid())
    {
        if (m_HistoryRestoreFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        {
            return;
        }

        try
        {
            m_PendingParsedSceneDocument = m_HistoryRestoreFuture.get();
        }
        catch (const std::exception& exception)
        {
            m_StatusMessage = m_PendingPlayRestore ? "Play restore failed while parsing the scene snapshot"
                                                   : "Undo/Redo failed while parsing the scene snapshot";
            TraceLog(LogLevel::Error, "EDITOR", TextFormat("%s: %s", m_StatusMessage.c_str(), exception.what()));
            clearPendingRestore();
            return;
        }

        if (!m_PendingParsedSceneDocument->m_IsValid)
        {
            m_StatusMessage = m_PendingPlayRestore ? "Play restore failed: the scene snapshot is invalid"
                                                   : "Undo/Redo failed: the scene snapshot is invalid";
            TraceLog(LogLevel::Error, "EDITOR", m_StatusMessage.c_str());
            clearPendingRestore();
            return;
        }

        m_vPendingGeometryResults.resize(m_PendingParsedSceneDocument->m_Document["entities"].size());
        try
        {
            for (auto& meshSnapshot : m_PendingParsedSceneDocument->m_vEditableMeshes)
            {
                const size_t entityIndex = meshSnapshot.m_EntityIndex;
                CEditableMesh editableMesh = std::move(meshSnapshot.m_Mesh);
                m_vPendingGeometryFutures.emplace_back(entityIndex,
                                                       m_CpuTaskPool.Submit("Build editable mesh geometry",
                                                                            [editableMesh = std::move(editableMesh)]()
                                                                            {
                                                                                return BuildEditableMeshData(
                                                                                    editableMesh);
                                                                            }));
            }
        }
        catch (const std::exception& exception)
        {
            m_StatusMessage = m_PendingPlayRestore ? "Play restore failed to schedule geometry processing"
                                                   : "Undo/Redo failed to schedule geometry processing";
            TraceLog(LogLevel::Error, "EDITOR", TextFormat("%s: %s", m_StatusMessage.c_str(), exception.what()));
            clearPendingRestore();
            return;
        }
    }

    for (const auto& geometryFuture : m_vPendingGeometryFutures)
    {
        if (geometryFuture.second.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        {
            return;
        }
    }

    try
    {
        for (auto& geometryFuture : m_vPendingGeometryFutures)
        {
            SEditableMeshBuildData buildData = geometryFuture.second.get();
            if (!buildData.m_IsValid || geometryFuture.first >= m_vPendingGeometryResults.size())
            {
                m_StatusMessage = m_PendingPlayRestore ? "Play restore failed: editable mesh geometry is invalid"
                                                       : "Undo/Redo failed: editable mesh geometry is invalid";
                TraceLog(LogLevel::Error, "EDITOR", m_StatusMessage.c_str());
                clearPendingRestore();
                return;
            }
            m_vPendingGeometryResults[geometryFuture.first] = std::move(buildData);
        }
    }
    catch (const std::exception& exception)
    {
        m_StatusMessage = m_PendingPlayRestore ? "Play restore failed while processing editable mesh geometry"
                                               : "Undo/Redo failed while processing editable mesh geometry";
        TraceLog(LogLevel::Error, "EDITOR", TextFormat("%s: %s", m_StatusMessage.c_str(), exception.what()));
        clearPendingRestore();
        return;
    }

    if (!m_PendingPlayRestore)
    {
        std::stack<quark::SSceneSnapshot>& source = m_PendingHistoryIsUndo ? m_UndoStack : m_RedoStack;
        if (source.empty())
        {
            m_StatusMessage = "Undo/Redo cancelled: history changed while restoring";
            clearPendingRestore();
            return;
        }
    }

    if (!RestoreSnapshot(m_Scene, *m_PendingParsedSceneDocument, *m_PendingHistorySnapshot, m_Assets, m_Lights,
                         m_ComponentFactories, m_vPendingGeometryResults))
    {
        m_StatusMessage = m_PendingPlayRestore ? "Play restore failed: could not restore the scene snapshot"
                                               : "Undo/Redo failed: could not restore the scene snapshot";
        TraceLog(LogLevel::Error, "EDITOR", m_StatusMessage.c_str());
        clearPendingRestore();
        return;
    }

    if (m_PendingPlayRestore)
    {
        m_PlayModeSnapshot.reset();
    }
    else
    {
        std::stack<quark::SSceneSnapshot>& source = m_PendingHistoryIsUndo ? m_UndoStack : m_RedoStack;
        std::stack<quark::SSceneSnapshot>& destination = m_PendingHistoryIsUndo ? m_RedoStack : m_UndoStack;
        source.pop();
        PushHistory(destination, *m_PendingCurrentSnapshot, m_Preferences.m_UndoHistoryLimit);
        m_SceneDirty = true;
    }
    m_StatusMessage.clear();
    clearPendingRestore();
}

void CEditor::Undo()
{
    StartHistoryRestore(true);
}

void CEditor::Redo()
{
    StartHistoryRestore(false);
}

void CEditor::HandleInput()
{
    if (m_IsPlaying || IsHistoryRestorePending())
    {
        return;
    }

    ImGuiIO& io = ImGui::GetIO();
    const bool keyboardAvailable = !io.WantTextInput;
    const bool ctrlDown = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    const bool cameraCapturing = IsCursorHidden() || IsMouseButtonDown(MOUSE_BUTTON_RIGHT);
    const bool gizmoHotkeyAllowed = keyboardAvailable && !ctrlDown && !cameraCapturing;

    if (gizmoHotkeyAllowed && IsKeyPressed(KEY_P))
    {
        m_Ui.m_MeshEdit.m_GizmoMode = ImGuizmo::TRANSLATE;
    }
    if (gizmoHotkeyAllowed && IsKeyPressed(KEY_R))
    {
        m_Ui.m_MeshEdit.m_GizmoMode = ImGuizmo::ROTATE;
    }
    if (gizmoHotkeyAllowed && IsKeyPressed(KEY_S))
    {
        m_Ui.m_MeshEdit.m_GizmoMode = ImGuizmo::SCALE;
    }

    if (IsFileDropped())
    {
        FilePathList dropped = LoadDroppedFiles();
        bool importedAny = false;

        std::error_code ec;

        if (m_CurrentAssetPath.empty())
        {
            if (!m_ProjectPath.empty())
            {
                m_CurrentAssetPath = fs::path(m_ProjectPath) / "resources";
            }
            else
            {
                m_CurrentAssetPath = fs::current_path() / "projects" / "default" / "resources";
            }
            fs::create_directories(m_CurrentAssetPath, ec);
        }

        for (unsigned int i = 0; i < dropped.count; i++)
        {
            importedAny = ImportPathToResources(fs::path(dropped.paths[i]), m_CurrentAssetPath) || importedAny;
        }

        UnloadDroppedFiles(dropped);

        if (importedAny)
        {
            SaveState();
            m_Assets.RequestRefresh(m_ProjectPath);
        }
    }

    const bool ctrl = (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL)) && keyboardAvailable;
    const bool shiftDown = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);

    if (ctrl && shiftDown && IsKeyPressed(KEY_S))
    {
        CSceneFileService::SaveAs(*this);
    }
    else if (ctrl && IsKeyPressed(KEY_S))
    {
        SaveActiveScene();
    }

    if (ctrl && shiftDown && IsKeyPressed(KEY_N))
    {
        CreateEmptyEntity(-1);
    }

    if (keyboardAvailable && IsKeyPressed(KEY_F2) && m_Scene.m_Selected >= 0 &&
        m_Scene.m_vSelectedEntities.size() <= 1 && !m_Ui.m_AssetBrowser.m_WindowFocused)
    {
        BeginEntityRename(m_Scene.m_Selected);
    }

    const float now = static_cast<float>(GetTime());
    const bool animationFocused = m_Ui.m_AnimatorWindow.IsFocused() || m_Ui.m_AnimationWindow.IsFocused();

    if (ctrl && IsKeyDown(KEY_Z))
    {
        if (m_Ui.m_MeshEdit.m_Undo.ShouldFire(now) && !(animationFocused && m_Ui.m_AnimationUndo.Undo(*this)))
        {
            Undo();
        }
    }
    else
    {
        m_Ui.m_MeshEdit.m_Undo.Release();
    }

    if (ctrl && IsKeyDown(KEY_Y))
    {
        if (m_Ui.m_MeshEdit.m_Redo.ShouldFire(now) && !(animationFocused && m_Ui.m_AnimationUndo.Redo(*this)))
        {
            Redo();
        }
    }
    else
    {
        m_Ui.m_MeshEdit.m_Redo.Release();
    }

    CEntity* pEntity = m_Scene.GetSelected();

    if (ctrl && !animationFocused && !m_Ui.m_Console.IsFocused() && IsKeyDown(KEY_C))
    {
        if (m_Ui.m_MeshEdit.m_Copy.ShouldFire(now))
        {
            CEntityClipboard::Copy(*this);
        }
    }
    else
    {
        m_Ui.m_MeshEdit.m_Copy.Release();
    }

    if (ctrl && !animationFocused && IsKeyDown(KEY_V))
    {
        if (m_Ui.m_MeshEdit.m_Paste.ShouldFire(now))
        {
            CEntityClipboard::Paste(*this);
        }
    }
    else
    {
        m_Ui.m_MeshEdit.m_Paste.Release();
    }

    if (ctrl && !animationFocused && IsKeyDown(KEY_D))
    {
        if (m_Ui.m_MeshEdit.m_Duplicate.ShouldFire(now))
        {
            CSceneEntityCommands::DuplicateSelection(*this);
        }
    }
    else
    {
        m_Ui.m_MeshEdit.m_Duplicate.Release();
    }

    if (keyboardAvailable && ctrl && IsKeyPressed(KEY_G))
    {
        CSceneEntityCommands::GroupSelection(*this);
    }

    if (keyboardAvailable && !animationFocused && IsKeyPressed(KEY_DELETE))
    {
        CSceneEntityCommands::DeleteSelection(*this);
    }

    if (m_Assets.PollResources(m_ProjectPath, m_Scene, GetTime()))
    {
        m_Previews.InvalidateModelPreviews();
        m_Previews.InvalidateMaterialPreviews();
        m_Ui.m_AssetBrowser.m_DependencyCachePath.clear();
        m_Ui.m_AssetBrowser.m_vCachedFileDependencies.clear();
        m_Ui.m_AssetBrowser.m_DependencyCacheReady = false;

        if (m_Ui.m_ModelViewer.m_Visible && !m_Ui.m_ModelViewer.m_AssetName.empty())
        {
            const CModelAsset* pAsset = m_Assets.FindModelByName(m_Ui.m_ModelViewer.m_AssetName);
            if (!pAsset || !OpenModelViewerForAsset(m_Ui.m_ModelViewer, *pAsset))
            {
                m_Ui.m_ModelViewer.ReleasePreviewModel();
                m_Ui.m_ModelViewer.m_Visible = false;
                m_Ui.m_ModelViewer.m_AssetName.clear();
            }
        }

        if (m_Ui.m_MaterialViewer.m_Visible)
        {
            if (!OpenMaterialViewerForPath(*this, m_Ui.m_MaterialViewer, m_Ui.m_MaterialViewer.m_CurrentPath))
            {
                m_Ui.m_MaterialViewer.ReleasePreviewModel();
                m_Ui.m_MaterialViewer.m_Visible = false;
            }
        }
    }

    PollDevkitExtraction();
    PollScriptHotReload();
}

void CEditor::SyncSceneScriptFields()
{
    auto& scriptEngine = quark::script::CScriptEngine::Get();
    scriptEngine.RefreshAvailableScripts(m_ProjectPath);

    for (auto& entity : m_Scene.m_vEntities)
    {
        CScriptComponent* pScript = entity.GetScriptComponent();
        if (!pScript || pScript->m_ScriptName.empty())
        {
            continue;
        }

        std::string headerPath = scriptEngine.FindScriptHeaderPath(pScript->m_ScriptName);
        if (headerPath.empty())
        {
            headerPath = pScript->m_ScriptPath;
        }
        if (headerPath.empty())
        {
            continue;
        }

        quark::script::SParsedScriptInfo parsedInfo;
        if (quark::script::CScriptHeaderParser::ParseHeader(headerPath, parsedInfo))
        {
            pScript->m_ScriptPath = headerPath;
            pScript->SyncWithHeaderFields(parsedInfo.m_vFields);
        }
    }
}

void CEditor::PollDevkitExtraction()
{
    const bool extracting = quark::CBundledDevkit::Get().IsExtracting();
    if (extracting && !m_DevkitStatusShown)
    {
        SetStatusMessage(CLanguageManager::Get().Word("preparing_toolchain"));
        m_DevkitStatusShown = true;
    }
    else if (!extracting && m_DevkitStatusShown)
    {
        if (m_StatusMessage == CLanguageManager::Get().Word("preparing_toolchain"))
        {
            SetStatusMessage("");
        }
        m_DevkitStatusShown = false;
    }
}

void CEditor::PollScriptWatch()
{
    if (m_ScriptWatchFuture.valid())
    {
        if (m_ScriptWatchFuture.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready)
        {
            return;
        }
        SScriptWatchResult result = m_ScriptWatchFuture.get();
        if (result.m_ProjectPath == m_ProjectPath)
        {
            ApplyScriptWatch(result);
        }
    }

    const double now = GetTime();
    if (now - m_LastScriptWatchTime < 0.5)
    {
        return;
    }
    m_LastScriptWatchTime = now;
    m_ScriptWatchFuture = std::async(std::launch::async,
                                     [projectPath = m_ProjectPath]()
                                     {
                                         return ScanScriptFiles(projectPath);
                                     });
}

void CEditor::ApplyScriptWatch(SScriptWatchResult& result)
{
    const bool projectChanged = m_ScriptWatchProjectPath != m_ProjectPath;
    if (!projectChanged && result.m_FileTimes == m_ScriptFileTimes)
    {
        return;
    }
    m_ScriptWatchProjectPath = m_ProjectPath;
    m_ScriptFileTimes = std::move(result.m_FileTimes);
    m_ScriptBuildError.clear();
    if (!projectChanged)
    {
        SyncSceneScriptFields();
    }
    if (result.m_HasSources)
    {
        m_ScriptHotReloadPending = true;
    }
}

void CEditor::PollScriptHotReload()
{
    auto& scriptEngine = quark::script::CScriptEngine::Get();
    bool scriptBuildFinished = false;
    bool scriptBuildFailed = false;

    if (m_ScriptHotReloadInProgress && m_ScriptHotReloadFuture.valid())
    {
        if (m_ScriptHotReloadFuture.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready)
        {
            const SScriptHotReloadResult result = m_ScriptHotReloadFuture.get();
            m_ScriptHotReloadInProgress = false;
            scriptBuildFinished = true;

            m_ScriptBuildError = result.m_ErrorMessage;
            if (result.m_Succeeded)
            {
                m_ScriptBuildError.clear();
                SyncSceneScriptFields();
                scriptEngine.LogMessage(quark::script::EScriptLogLevel::INFO, "Hot Reload: GameScripts.dll is ready");
                SetStatusMessage(m_IsPlaying ? CLanguageManager::Get().Word("scripts_rebuilt_next_play")
                                             : CLanguageManager::Get().Word("scripts_reloaded"));
            }
            else
            {
                scriptBuildFailed = true;
                if (m_ScriptBuildError.empty())
                {
                    m_ScriptBuildError = "Unknown error";
                }
                scriptEngine.LogBuildErrors("Hot Reload failed", result.m_ErrorMessage);
                SetStatusMessage(CLanguageManager::Get().Word("script_hot_reload_failed"));
            }
        }
    }

    if (m_ProjectPath.empty())
    {
        return;
    }

    PollScriptWatch();

    if (m_ScriptHotReloadPending && !m_ScriptHotReloadInProgress && !m_BuildInProgress)
    {
        m_ScriptHotReloadPending = false;
        m_ScriptHotReloadInProgress = true;

        const std::string projectPath = m_ProjectPath;
        const std::string gameName = std::filesystem::path(projectPath).filename().string();
        SetStatusMessage(CLanguageManager::Get().Word("rebuilding_scripts"));
        scriptEngine.LogMessage(quark::script::EScriptLogLevel::INFO, "Hot Reload: rebuilding GameScripts.dll...");

        m_ScriptHotReloadFuture = std::async(std::launch::async,
                                             [projectPath, gameName]() -> SScriptHotReloadResult
                                             {
                                                 SScriptHotReloadResult res;
                                                 res.m_Succeeded = quark::script::CScriptBuilder::Build(
                                                     projectPath, gameName, res.m_ErrorMessage, nullptr, false);
                                                 return res;
                                             });
    }

    if (scriptBuildFailed && !m_ScriptHotReloadPending && !m_ScriptHotReloadInProgress)
    {
        m_PendingPlayStart = false;
    }
    else if (m_PendingPlayStart && !m_ScriptHotReloadPending && !m_ScriptHotReloadInProgress && !m_BuildInProgress)
    {
        m_PendingPlayStart = false;
        StartPlayMode(scriptBuildFinished);
    }
}
