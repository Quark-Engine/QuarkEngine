#include "editor/editor_prefab_stage.h"

#include "application_plugin_bridge.h"
#include "editor/editor.h"
#include "editor/editor_entity.h"
#include "engine/scene_runtime.h"
#include "imgui.h"
#include "language_manager.h"

#include <exception>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

namespace
{
    bool ReadPrefab(const std::filesystem::path& prefabPath)
    {
        std::ifstream file(prefabPath);
        if (!file.is_open())
        {
            return false;
        }
        std::stringstream buffer;
        buffer << file.rdbuf();
        return quark::CSceneDocument::ParsePrefab(buffer.str()).m_IsValid;
    }

    void ClearScene(CEditor& editor)
    {
        editor.m_Scene.ReleaseResources();
        editor.m_Lights.Reset();
        editor.m_Scene.m_vEntities.clear();
        editor.m_Scene.m_Selected = -1;
        editor.m_Scene.m_vSelectedEntities.clear();
        editor.m_Scene.MarkHierarchyDirty();
    }

    bool RestoreScene(CEditor& editor, const quark::SSceneSnapshot& snapshot)
    {
        CScene restored;
        restored.m_pComponentRegistry = editor.m_Scene.m_pComponentRegistry;
        try
        {
            if (!quark::CSceneDocument::Deserialize(snapshot.Document(), restored, editor.m_ComponentFactories))
            {
                return false;
            }
        }
        catch (const std::exception& exception)
        {
            TraceLog(LogLevel::Error, "PREFAB", TextFormat("Failed to restore the scene: %s", exception.what()));
            return false;
        }
        ClearScene(editor);
        editor.m_Scene.m_vEntities = std::move(restored.m_vEntities);
        editor.m_Scene.m_Fog = restored.m_Fog;
        editor.m_Scene.m_Selected = snapshot.m_Selected;
        editor.m_Scene.m_vSelectedEntities = snapshot.m_vSelectedEntities;
        quark::CSceneRuntime::RestoreSceneEntityModels(editor.m_Scene, editor.m_Assets);
        quark::CSceneRuntime::ResetSceneLightRuntime(editor.m_Scene, editor.m_Lights);
        editor.m_Scene.BumpTransformRevision();
        editor.m_Scene.MarkHierarchyDirty();
        return true;
    }

    int FindSingleRoot(const CScene& scene)
    {
        int rootIndex = -1;
        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            if (scene.m_vEntities[static_cast<size_t>(entityIndex)].m_ParentId >= 0)
            {
                continue;
            }
            if (rootIndex >= 0)
            {
                return -1;
            }
            rootIndex = entityIndex;
        }
        return rootIndex;
    }

    bool HasInstances(const CScene& scene, const std::filesystem::path& prefabPath)
    {
        const std::filesystem::path normalized = prefabPath.lexically_normal();
        for (const CEntity& entity : scene.m_vEntities)
        {
            if (!entity.m_PrefabPath.empty() &&
                std::filesystem::path(entity.m_PrefabPath).lexically_normal() == normalized)
            {
                return true;
            }
        }
        return false;
    }
} // anonymous

bool CPrefabStage::IsActive(const CEditor& editor)
{
    return editor.m_PrefabStage.m_Active;
}

bool CPrefabStage::HasUnsavedSceneChanges(const CEditor& editor)
{
    return editor.m_PrefabStage.m_Active && editor.m_PrefabStage.m_SceneDirty;
}

bool CPrefabStage::Open(CEditor& editor, const std::filesystem::path& prefabPath)
{
    CLanguageManager& lang = CLanguageManager::Get();
    if (editor.m_IsPlaying || editor.IsHistoryRestorePending())
    {
        editor.SetStatusMessage(lang.Word("prefab_mode_busy"));
        return false;
    }
    SPrefabStageState& stage = editor.m_PrefabStage;
    if (stage.m_Active)
    {
        if (stage.m_PrefabPath.lexically_normal() == prefabPath.lexically_normal())
        {
            return true;
        }
        if (!Close(editor, editor.m_SceneDirty))
        {
            return false;
        }
    }
    if (!ReadPrefab(prefabPath))
    {
        editor.SetStatusMessage(TextFormat("Failed to open prefab %s", prefabPath.filename().string().c_str()));
        return false;
    }

    stage.m_SceneSnapshot = quark::CSceneDocument::CaptureSnapshot(editor.m_Scene);
    stage.m_ScenePath = editor.m_ActiveScenePath;
    stage.m_SceneDirty = editor.m_SceneDirty;
    stage.m_PrefabPath = prefabPath;
    stage.m_PrefabSaved = false;
    stage.m_ShowClosePrompt = false;
    std::swap(stage.m_UndoStack, editor.m_UndoStack);
    std::swap(stage.m_RedoStack, editor.m_RedoStack);
    while (!editor.m_UndoStack.empty())
    {
        editor.m_UndoStack.pop();
    }
    while (!editor.m_RedoStack.empty())
    {
        editor.m_RedoStack.pop();
    }

    ClearScene(editor);
    const std::vector<int> vCreated =
        CEntityFactory::InstantiatePrefab(editor.m_Scene, editor.m_Assets, prefabPath, editor.m_ComponentFactories, -1);
    if (vCreated.empty())
    {
        std::swap(stage.m_UndoStack, editor.m_UndoStack);
        std::swap(stage.m_RedoStack, editor.m_RedoStack);
        RestoreScene(editor, stage.m_SceneSnapshot);
        editor.m_SceneDirty = stage.m_SceneDirty;
        stage = SPrefabStageState{};
        editor.SetStatusMessage(TextFormat("Failed to open prefab %s", prefabPath.filename().string().c_str()));
        return false;
    }

    stage.m_Active = true;
    editor.m_Scene.SelectEntity(vCreated.front(), false);
    editor.m_SceneDirty = false;
    editor.RequestSceneRedraw();
    DispatchPluginEvent(PLUGIN_EVENT_SCENE_LOADED);
    editor.SetStatusMessage(TextFormat("%s: %s", lang.Word("prefab_mode"), prefabPath.filename().string().c_str()));
    return true;
}

bool CPrefabStage::Save(CEditor& editor)
{
    SPrefabStageState& stage = editor.m_PrefabStage;
    if (!stage.m_Active)
    {
        return false;
    }
    const int rootIndex = FindSingleRoot(editor.m_Scene);
    if (rootIndex < 0)
    {
        editor.SetStatusMessage(CLanguageManager::Get().Word("prefab_single_root"));
        return false;
    }
    if (!CEntityFactory::SavePrefabToFile(editor.m_Scene, rootIndex, stage.m_PrefabPath))
    {
        editor.SetStatusMessage(TextFormat("Failed to save prefab %s", stage.m_PrefabPath.filename().string().c_str()));
        return false;
    }
    stage.m_PrefabSaved = true;
    editor.m_SceneDirty = false;
    editor.SetStatusMessage(TextFormat("Saved prefab: %s", stage.m_PrefabPath.filename().string().c_str()));
    return true;
}

bool CPrefabStage::Close(CEditor& editor, bool save)
{
    SPrefabStageState& stage = editor.m_PrefabStage;
    if (!stage.m_Active || editor.IsHistoryRestorePending())
    {
        return false;
    }
    if (save && !Save(editor))
    {
        return false;
    }
    if (!RestoreScene(editor, stage.m_SceneSnapshot))
    {
        editor.SetStatusMessage("Failed to restore the scene after prefab mode");
        return false;
    }

    editor.m_UndoStack = std::move(stage.m_UndoStack);
    editor.m_RedoStack = std::move(stage.m_RedoStack);
    editor.m_ActiveScenePath = stage.m_ScenePath;
    editor.m_SceneDirty = stage.m_SceneDirty;
    const std::filesystem::path prefabPath = stage.m_PrefabPath;
    const bool prefabSaved = stage.m_PrefabSaved;
    stage = SPrefabStageState{};

    int syncedCount = 0;
    if (prefabSaved && HasInstances(editor.m_Scene, prefabPath))
    {
        editor.SaveState();
        syncedCount = CEntityFactory::SyncPrefabInstances(editor.m_Scene, editor.m_Assets, prefabPath,
                                                          editor.m_ComponentFactories, -1);
        editor.m_SceneDirty = true;
    }
    editor.RequestSceneRedraw();
    DispatchPluginEvent(PLUGIN_EVENT_SCENE_LOADED);
    editor.SetStatusMessage(prefabSaved ? TextFormat("Prefab %s saved (synced %d instance(s))",
                                                     prefabPath.filename().string().c_str(), syncedCount)
                                        : "Returned to the scene");
    return true;
}

void CPrefabStage::RequestClose(CEditor& editor)
{
    if (!editor.m_PrefabStage.m_Active)
    {
        return;
    }
    if (editor.m_SceneDirty)
    {
        editor.m_PrefabStage.m_ShowClosePrompt = true;
        return;
    }
    Close(editor, false);
}

void CPrefabStage::DrawHeader(CEditor& editor)
{
    SPrefabStageState& stage = editor.m_PrefabStage;
    if (!stage.m_Active)
    {
        return;
    }
    CLanguageManager& lang = CLanguageManager::Get();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.12f, 0.22f, 0.34f, 1.0f));
    const float barHeight = ImGui::GetFrameHeight() + ImGui::GetStyle().WindowPadding.y * 2.0f;
    if (ImGui::BeginChild("##prefab_stage_bar", ImVec2(0.0f, barHeight), ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar))
    {
        const std::string backLabel = std::string("< ") + lang.Word("scene");
        if (ImGui::Button(backLabel.c_str()))
        {
            RequestClose(editor);
        }
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImVec4(0.45f, 0.78f, 1.0f, 1.0f), "%s%s", stage.m_PrefabPath.filename().string().c_str(),
                           editor.m_SceneDirty ? " *" : "");
        const char* pSaveLabel = lang.Word("save");
        const float saveWidth = ImGui::CalcTextSize(pSaveLabel).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        ImGui::SameLine();
        const float availableWidth = ImGui::GetContentRegionAvail().x;
        if (availableWidth > saveWidth)
        {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + availableWidth - saveWidth);
        }
        ImGui::BeginDisabled(!editor.m_SceneDirty);
        if (ImGui::Button(pSaveLabel))
        {
            Save(editor);
        }
        ImGui::EndDisabled();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    const std::string promptTitle = std::string(lang.Word("unsaved_changes")) + "###PrefabStageClosePrompt";
    if (stage.m_ShowClosePrompt)
    {
        ImGui::OpenPopup(promptTitle.c_str());
        stage.m_ShowClosePrompt = false;
    }
    if (ImGui::BeginPopupModal(promptTitle.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::Text(lang.Word("prefab_unsaved_message"), stage.m_PrefabPath.filename().string().c_str());
        if (ImGui::Button(lang.Word("save")))
        {
            Close(editor, true);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(lang.Word("dont_save")))
        {
            Close(editor, false);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(lang.Word("cancel")))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
