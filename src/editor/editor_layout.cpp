#include "editor/editor_layout.h"

#include "editor/editor.h"
#include "editor/editor_state.h"
#include "editor/editor_preferences.h"
#include "language_manager.h"
#include "imgui_internal.h"

#include <string>

#define lang CLanguageManager::Get()

void CEditorLayout::Reset(ImGuiID dockspaceId, CEditor& editor)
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
    ImGui::DockBuilderDockWindow("###LightingWindow", dockIdRight);
    ImGui::DockBuilderDockWindow(lang.Word("assets"), dockIdBottom);
    ImGui::DockBuilderDockWindow(lang.Word("console"), dockIdBottom);
    ImGui::DockBuilderDockWindow(lang.Word("profiler"), dockIdBottom);
    ImGui::DockBuilderDockWindow("###LocalizationWindow", dockIdBottom);
    ImGui::DockBuilderDockWindow("###AnimatorWindow", dockIdBottom);
    ImGui::DockBuilderDockWindow("###AnimationWindow", dockIdBottom);
    for (const std::string& windowName : editor.m_Ui.m_Layout.m_vPluginWindows)
    {
        ImGui::DockBuilderDockWindow(windowName.c_str(), dockIdBottom);
    }
    ImGui::DockBuilderDockWindow(lang.Word("game"), dockMainId);
    ImGui::DockBuilderDockWindow(lang.Word("scene"), dockMainId);

    ImGui::DockBuilderFinish(dockspaceId);
    editor.m_Ui.m_Layout.m_BottomDockId = dockIdBottom;
    editor.m_Ui.m_Layout.m_DefaultTabFocusFrames = 4;

    CPreferences& preferences = editor.m_Preferences;
    preferences.m_ShowHierarchy = true;
    preferences.m_ShowInspector = true;
    preferences.m_ShowAssets = true;
    preferences.m_ShowScene = true;
}

void CEditorLayout::EnsureInitialized(CEditor& editor, ImGuiID dockspaceId)
{
    SLayoutState& layout = editor.m_Ui.m_Layout;
    if (layout.m_DefaultTabFocusFrames > 0)
    {
        --layout.m_DefaultTabFocusFrames;
        if (layout.m_DefaultTabFocusFrames == 1)
        {
            ImGui::SetWindowFocus(lang.Word("assets"));
        }
        else if (layout.m_DefaultTabFocusFrames == 0)
        {
            ImGui::SetWindowFocus(lang.Word("scene"));
        }
    }
    if (layout.m_LayoutChecked)
    {
        return;
    }
    layout.m_LayoutChecked = true;
    if (ImGui::DockBuilderGetNode(dockspaceId) == nullptr)
    {
        Reset(dockspaceId, editor);
    }
}
