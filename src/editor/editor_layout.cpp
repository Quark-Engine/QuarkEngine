#include "editor/editor_layout.h"

#include "editor/editor.h"
#include "editor/editor_state.h"
#include "editor/editor_preferences.h"
#include "language_manager.h"
#include "imgui_internal.h"

#define lang CLanguageManager::Get()

void CEditorLayout::Reset(ImGuiID dockspaceId, CPreferences& preferences)
{
    ImGui::DockBuilderRemoveNode(dockspaceId);
    ImGui::DockBuilderAddNode(
        dockspaceId, ImGuiDockNodeFlags(ImGuiDockNodeFlags_PassthruCentralNode) | ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspaceId, ImGui::GetMainViewport()->Size);

    ImGuiID dockMainId = dockspaceId;
    ImGuiID dockIdLeft = ImGui::DockBuilderSplitNode(dockMainId, ImGuiDir_Left, 0.20f, nullptr, &dockMainId);
    ImGuiID dockIdRight = ImGui::DockBuilderSplitNode(dockMainId, ImGuiDir_Right, 0.25f, nullptr, &dockMainId);
    ImGuiID dockIdBottom = ImGui::DockBuilderSplitNode(dockMainId, ImGuiDir_Down, 0.30f, nullptr, &dockMainId);

    ImGui::DockBuilderDockWindow(lang.Word("hierarchy"), dockIdLeft);
    ImGui::DockBuilderDockWindow(lang.Word("inspector"), dockIdRight);
    ImGui::DockBuilderDockWindow(lang.Word("assets"), dockIdBottom);
    ImGui::DockBuilderDockWindow(lang.Word("console"), dockIdBottom);
    ImGui::DockBuilderDockWindow(lang.Word("profiler"), dockIdBottom);
    ImGui::DockBuilderDockWindow(lang.Word("game"), dockMainId);
    ImGui::DockBuilderDockWindow(lang.Word("scene"), dockMainId);

    ImGui::DockBuilderFinish(dockspaceId);

    preferences.m_ShowHierarchy = true;
    preferences.m_ShowInspector = true;
    preferences.m_ShowAssets = true;
    preferences.m_ShowScene = true;
}

void CEditorLayout::EnsureInitialized(CEditor& editor, ImGuiID dockspaceId)
{
    if (editor.m_Ui.m_Layout.m_LayoutChecked)
    {
        return;
    }
    editor.m_Ui.m_Layout.m_LayoutChecked = true;
    if (ImGui::DockBuilderGetNode(dockspaceId) == nullptr)
    {
        Reset(dockspaceId, editor.m_Preferences);
    }
}
