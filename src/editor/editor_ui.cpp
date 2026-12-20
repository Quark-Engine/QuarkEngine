#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define CloseWindow WinCloseWindow
#define ShowCursor WinShowCursor
#define Rectangle WinRectangle
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#undef CloseWindow
#undef ShowCursor
#undef Rectangle
#undef near
#undef far
#endif

#include "editor/editor.h"
#include "gui/gui_renderer_bridge.h"
#include "scripting/script_engine.h"

#include "application_plugin_bridge.h"

#include "camera.h"
#include "editor/editor_assets.h"
#include "editor/editor_components_ui.h"
#include "editor/editor_desktop.h"
#include "editor/editor_entity.h"
#include "editor/editor_entity_clipboard.h"
#include "editor/editor_entity_commands.h"
#include "editor/editor_gizmo.h"
#include "editor/editor_hierarchy_utils.h"
#include "editor/editor_language_catalog.h"
#include "editor/editor_layout.h"
#include "editor/editor_multi_edit.h"
#include "editor/editor_prefab_stage.h"
#include "editor/editor_polygon_edit.h"
#include "editor/editor_preferences.h"
#include "editor/editor_scene_drop.h"
#include "editor/editor_scene_file.h"
#include "editor/editor_scene_toolbar.h"
#include "editor/runtime_builder.h"
#include "editor/editor_state.h"
#include "editor/editor_status_bar.h"
#include "editor/editor_theme.h"
#include "editor/editor_utils.h"
#include "update_notice.h"
#include "editor/editor_viewers.h"
#include "engine/sorting_layers.h"
#include "engine/sprite_system.h"
#include "language_manager.h"
#include "plugins/plugin_manager.h"
#include "project.h"
#include "version.h"

#include "ImGuizmo.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "qcImGui.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#define lang CLanguageManager::Get()

namespace
{
    constexpr int SORTING_LAYERS_TAB = 4;

    void DrawRigidbodyBadge(const CEntity* pEntity, const CViewportState& viewport)
    {
        const CRigidbodyComponent* pBody = pEntity ? pEntity->GetRigidbodyComponent() : nullptr;
        const CRigidbody2DComponent* pBody2D = pEntity ? pEntity->Get<CRigidbody2DComponent>() : nullptr;
        char aBadge[160] = {};
        bool isKinematic = false;
        bool isSleeping = false;
        const auto stateText = [&isKinematic, &isSleeping]()
        {
            return isKinematic ? lang.Word("rb_kinematic") : lang.Word(isSleeping ? "rb_sleeping" : "rb_active");
        };
        if (pBody && pBody->m_Enabled)
        {
            isKinematic = pBody->m_IsKinematic;
            isSleeping = pBody->m_IsSleeping;
            std::snprintf(aBadge, sizeof(aBadge), "Rigidbody: %s | v=%.2f (%.1f, %.1f, %.1f)%s", stateText(),
                          pBody->m_Velocity.length(), pBody->m_Velocity.x, pBody->m_Velocity.y, pBody->m_Velocity.z,
                          pBody->m_IsGrounded ? " | Grounded" : "");
        }
        else if (pBody2D && pBody2D->m_Enabled && pBody2D->m_BodyType != ERigidbody2DType::STATIC)
        {
            isKinematic = pBody2D->m_BodyType == ERigidbody2DType::KINEMATIC;
            isSleeping = pBody2D->m_IsSleeping;
            std::snprintf(aBadge, sizeof(aBadge), "Rigidbody 2D: %s | v=%.2f (%.1f, %.1f)%s", stateText(),
                          std::hypot(pBody2D->m_Velocity.x, pBody2D->m_Velocity.y), pBody2D->m_Velocity.x,
                          pBody2D->m_Velocity.y, pBody2D->m_IsGrounded ? " | Grounded" : "");
        }
        else
        {
            return;
        }
        const ImU32 stateColor = isKinematic
            ? IM_COL32(205, 145, 255, 255)
            : (isSleeping ? IM_COL32(140, 180, 240, 255) : IM_COL32(85, 240, 130, 255));
        const ImVec2 textSize = ImGui::CalcTextSize(aBadge);
        const ImVec2 badgeMin(viewport.m_WindowPos.x + 10.0f,
                              viewport.m_WindowPos.y + viewport.m_WindowSize.y - textSize.y - 18.0f);
        const ImVec2 badgeMax(badgeMin.x + textSize.x + 14.0f, badgeMin.y + textSize.y + 8.0f);
        ImDrawList* pDraw = ImGui::GetWindowDrawList();
        pDraw->AddRectFilled(badgeMin, badgeMax, IM_COL32(18, 20, 26, 205), 4.0f);
        pDraw->AddRect(badgeMin, badgeMax, stateColor, 4.0f, 1.25f);
        pDraw->AddText(ImVec2(badgeMin.x + 7.0f, badgeMin.y + 4.0f), stateColor, aBadge);
    }

    float ElapsedMilliseconds(const std::chrono::steady_clock::time_point& start)
    {
        return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
    }

    enum class EGameViewSize
    {
        FREE,
        ASPECT,
        RESOLUTION,
        BUILD_WINDOW
    };

    struct SGameViewAspect
    {
        const char* m_pLabel;
        float m_Width;
        float m_Height;
        EGameViewSize m_Kind;
    };

    constexpr std::array<SGameViewAspect, 10> GAME_VIEW_ASPECTS = {
        { { "free_aspect", 0.0f, 0.0f, EGameViewSize::FREE },
          { "16:9", 16.0f, 9.0f, EGameViewSize::ASPECT },
          { "16:10", 16.0f, 10.0f, EGameViewSize::ASPECT },
          { "4:3", 4.0f, 3.0f, EGameViewSize::ASPECT },
          { "5:4", 5.0f, 4.0f, EGameViewSize::ASPECT },
          { "21:9", 21.0f, 9.0f, EGameViewSize::ASPECT },
          { "9:16", 9.0f, 16.0f, EGameViewSize::ASPECT },
          { "1920x1080", 1920.0f, 1080.0f, EGameViewSize::RESOLUTION },
          { "1280x720", 1280.0f, 720.0f, EGameViewSize::RESOLUTION },
          { "build_window", 0.0f, 0.0f, EGameViewSize::BUILD_WINDOW } }
    };

    SGameViewAspect ResolveGameViewAspect(int index, const SProjectBuildSettings& buildSettings)
    {
        SGameViewAspect aspect = GAME_VIEW_ASPECTS[static_cast<size_t>(
            std::clamp(index, 0, static_cast<int>(GAME_VIEW_ASPECTS.size()) - 1))];
        if (aspect.m_Kind == EGameViewSize::BUILD_WINDOW)
        {
            aspect.m_Width = static_cast<float>(std::clamp(buildSettings.m_WindowWidth, 320, 7680));
            aspect.m_Height = static_cast<float>(std::clamp(buildSettings.m_WindowHeight, 240, 4320));
        }
        return aspect;
    }

    std::string GameViewAspectLabel(const SGameViewAspect& aspect)
    {
        if (aspect.m_Kind == EGameViewSize::FREE)
        {
            return lang.Word(aspect.m_pLabel);
        }
        if (aspect.m_Kind != EGameViewSize::BUILD_WINDOW)
        {
            return aspect.m_pLabel;
        }
        return std::string(lang.Word(aspect.m_pLabel)) + " (" + std::to_string(static_cast<int>(aspect.m_Width)) + "x" +
            std::to_string(static_cast<int>(aspect.m_Height)) + ")";
    }

    std::vector<int> CollectLayerTargets(const CScene& scene, int inspectedIndex)
    {
        std::vector<int> vTargets;
        if (scene.IsSelected(inspectedIndex))
        {
            for (int selectedIndex : scene.m_vSelectedEntities)
            {
                if (selectedIndex >= 0 && selectedIndex < static_cast<int>(scene.m_vEntities.size()))
                {
                    vTargets.push_back(selectedIndex);
                }
            }
        }
        if (std::find(vTargets.begin(), vTargets.end(), inspectedIndex) == vTargets.end())
        {
            vTargets.push_back(inspectedIndex);
        }
        return vTargets;
    }

    bool LayerTargetsHaveChildren(const CScene& scene, const std::vector<int>& vTargets)
    {
        for (int targetIndex : vTargets)
        {
            if (!GetEntityChildren(scene, scene.m_vEntities[static_cast<size_t>(targetIndex)].m_Id).empty())
            {
                return true;
            }
        }
        return false;
    }

    void ApplyEntityLayer(CScene& scene, const std::vector<int>& vTargets, int layer, bool includeChildren)
    {
        for (int targetIndex : vTargets)
        {
            CEntity& target = scene.m_vEntities[static_cast<size_t>(targetIndex)];
            target.m_Layer = layer;
            if (!includeChildren)
            {
                continue;
            }
            for (int descendantId : GetEntityDescendants(scene, target.m_Id))
            {
                const int descendantIndex = scene.FindEntityIndexById(descendantId);
                if (descendantIndex >= 0)
                {
                    scene.m_vEntities[static_cast<size_t>(descendantIndex)].m_Layer = layer;
                }
            }
        }
    }

    ImVec2 FitAspect(const ImVec2& available, const SGameViewAspect& aspect)
    {
        if (aspect.m_Width <= 0.0f || aspect.m_Height <= 0.0f || available.x <= 0.0f || available.y <= 0.0f)
        {
            return available;
        }
        const float ratio = aspect.m_Width / aspect.m_Height;
        if (available.x / available.y > ratio)
        {
            return ImVec2(std::floor(available.y * ratio), std::floor(available.y));
        }
        return ImVec2(std::floor(available.x), std::floor(available.x / ratio));
    }
} // anonymous

void CViewportState::Release()
{
    if (m_RenderTexture.id != 0)
    {
        UnloadRenderTexture(m_RenderTexture);
        m_RenderTexture = { 0 };
    }
}

void CViewportState::Unload()
{
    Release();
}

int CEditor::GetOrCreateCanvasForUi(int contextParentIndex)
{
    int candidateIndex = contextParentIndex;
    if (candidateIndex < 0 && m_Scene.m_Selected >= 0 &&
        m_Scene.m_Selected < static_cast<int>(m_Scene.m_vEntities.size()))
    {
        candidateIndex = m_Scene.m_Selected;
    }

    if (candidateIndex >= 0 && candidateIndex < static_cast<int>(m_Scene.m_vEntities.size()))
    {
        int p = candidateIndex;
        while (p >= 0)
        {
            if (m_Scene.m_vEntities[p].GetCanvasComponent())
            {
                return m_Scene.m_vEntities[candidateIndex].m_Id;
            }
            int parentId = m_Scene.m_vEntities[p].m_ParentId;
            p = -1;
            for (size_t i = 0; i < m_Scene.m_vEntities.size(); ++i)
            {
                if (m_Scene.m_vEntities[i].m_Id == parentId)
                {
                    p = static_cast<int>(i);
                    break;
                }
            }
        }
    }

    for (size_t i = 0; i < m_Scene.m_vEntities.size(); ++i)
    {
        if (m_Scene.m_vEntities[i].GetCanvasComponent())
        {
            return m_Scene.m_vEntities[i].m_Id;
        }
    }

    CEntity canvasEntity = CEntityFactory::Canvas(m_Scene, ECanvasRenderMode::SCREEN_SPACE_OVERLAY, -1);
    m_Scene.m_vEntities.push_back(std::move(canvasEntity));
    const int canvasIndex = static_cast<int>(m_Scene.m_vEntities.size()) - 1;
    DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, canvasIndex);
    return m_Scene.m_vEntities[canvasIndex].m_Id;
}

void CEditor::DrawCreateUiMenuItems(int canvasParentId, int contextParentIndex)
{
    struct SUiMenuEntry
    {
        const char* m_pLabelKey;
        EUiObjectKind m_Kind;
        bool m_SeparatorBefore;
    };
    static constexpr SUiMenuEntry A_ENTRIES[] = { { "text", EUiObjectKind::TEXT, false },
                                                  { "image", EUiObjectKind::IMAGE, false },
                                                  { "button", EUiObjectKind::BUTTON, false },
                                                  { "toggle", EUiObjectKind::TOGGLE, false },
                                                  { "slider", EUiObjectKind::SLIDER, false },
                                                  { "canvas", EUiObjectKind::CANVAS, true },
                                                  { "panel", EUiObjectKind::PANEL, false },
                                                  { "scroll_view", EUiObjectKind::SCROLL_VIEW, false },
                                                  { "progress_bar", EUiObjectKind::PROGRESS_BAR, false } };
    for (const SUiMenuEntry& entry : A_ENTRIES)
    {
        if (entry.m_SeparatorBefore)
        {
            ImGui::Separator();
        }
        if (!ImGui::MenuItem(lang.Word(entry.m_pLabelKey)))
        {
            continue;
        }
        SaveState();
        const int parentId =
            entry.m_Kind == EUiObjectKind::CANVAS ? canvasParentId : GetOrCreateCanvasForUi(contextParentIndex);
        const int firstNewIndex = static_cast<int>(m_Scene.m_vEntities.size());
        const int entityIndex = CEntityFactory::CreateUiObject(m_Scene, entry.m_Kind, parentId);
        for (int createdIndex = firstNewIndex; createdIndex < static_cast<int>(m_Scene.m_vEntities.size());
             ++createdIndex)
        {
            DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, createdIndex);
        }
        if (entityIndex >= 0)
        {
            m_Scene.SelectEntity(entityIndex, false);
        }
    }
}

void CEditor::DrawUi(Shader shader, CFlyCamera& camera, SPluginContext* pPluginCtx)
{
    PollBuild();
    m_UiTimings = {};
    m_Ui.m_Viewport.m_Hovered = false;
    m_Ui.m_Viewport.m_Focused = false;
    m_Ui.m_Viewport.m_Visible = false;
    m_Ui.m_GameViewport.m_Hovered = false;
    m_Ui.m_GameViewport.m_Focused = false;
    m_Ui.m_GameViewport.m_Visible = false;
    const bool rtl = CLanguageManager::Get().m_Current == "arabic";
    if (rtl)
    {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowTitleAlign, ImVec2(1.0f, 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(1.0f, 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(1.0f, 0.5f));
    }

    const auto drawHistoryRestoreOverlay = [this]()
    {
        ImGuiViewport* pViewport = ImGui::GetMainViewport();
        if (!pViewport)
        {
            return;
        }
        ImGui::SetNextWindowPos(ImVec2(pViewport->GetCenter().x, pViewport->GetCenter().y), ImGuiCond_Always,
                                ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.9f);
        if (ImGui::Begin(lang.Word("restoring_scene"), nullptr,
                         ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs))
        {
            ImGui::TextUnformatted(m_StatusMessage.c_str());
        }
        ImGui::End();
    };

    ImVec4& selectionStyle = ImGui::GetStyle().Colors[ImGuiCol_HeaderActive];
    selectionStyle = ImVec4(m_Preferences.m_SelectionRed / 255.0f, m_Preferences.m_SelectionGreen / 255.0f,
                            m_Preferences.m_SelectionBlue / 255.0f, 1.0f);

    ImGuizmo::BeginFrame();

    const ImGuiID dockspaceId = ImGui::GetID("MainDockSpace");

    ImGui::BeginDisabled(IsHistoryRestorePending());
    DrawMainMenuBar(pPluginCtx, dockspaceId, camera);
    DrawTopToolbar(camera);
    CStatusBar::Draw(*this);
    ImGui::EndDisabled();

    CEditorLayout::EnsureInitialized(*this, dockspaceId);
    ImGui::DockSpaceOverViewport(dockspaceId, ImGui::GetMainViewport(), m_Ui.m_Layout.m_DockspaceFlags);

    ImGui::BeginDisabled(IsHistoryRestorePending());

    if (m_Preferences.m_ShowHierarchy)
    {
        const auto panelStart = std::chrono::steady_clock::now();
        DrawHierarchyPanel(pPluginCtx);
        m_UiTimings.m_HierarchyMs = ElapsedMilliseconds(panelStart);
    }
    if (m_Preferences.m_ShowInspector)
    {
        const auto panelStart = std::chrono::steady_clock::now();
        DrawInspectorPanel(shader, pPluginCtx);
        m_UiTimings.m_InspectorMs = ElapsedMilliseconds(panelStart);
    }
    if (m_Preferences.m_ShowScene)
    {
        const auto panelStart = std::chrono::steady_clock::now();
        DrawScenePanel(camera, pPluginCtx);
        m_UiTimings.m_ScenePanelMs = ElapsedMilliseconds(panelStart);
    }
    if (m_ShowGameView)
    {
        const auto panelStart = std::chrono::steady_clock::now();
        DrawGamePanel(camera);
        m_UiTimings.m_ScenePanelMs += ElapsedMilliseconds(panelStart);
    }
    else
    {
        m_GameViewActive = false;
    }

    if (m_Preferences.m_ShowAssets)
    {
        const auto panelStart = std::chrono::steady_clock::now();
        DrawAssetsUi();
        m_UiTimings.m_AssetsMs = ElapsedMilliseconds(panelStart);
    }
    const auto viewerStart = std::chrono::steady_clock::now();
    DrawModelViewerWindow(m_Ui.m_ModelViewer);
    DrawMaterialViewerWindow(*this, m_Ui.m_MaterialViewer, m_Scene.GetSelected(), shader);
    m_UiTimings.m_ModelViewerMs = ElapsedMilliseconds(viewerStart);

    DrawAboutModal();
    DrawPreferencesUi(camera, pPluginCtx);
    if (m_pUpdateNotice)
    {
        m_pUpdateNotice->DrawChangelogPopup();
    }
    DrawConfirmationModals();
    DrawBuildSettingsModal();
    DrawProjectSettingsModal();
    DrawBuildConsole();
    DrawConsoleWindow();
    DrawProfilerWindow();
    m_Ui.m_AnimatorWindow.Draw(*this);
    m_Ui.m_AnimationWindow.Draw(*this);
    m_Ui.m_AnimationUndo.Update(*this);
    ImGui::EndDisabled();

    if (IsHistoryRestorePending())
    {
        drawHistoryRestoreOverlay();
    }

    if (rtl)
    {
        ImGui::PopStyleVar(3);
    }
}

void CEditor::DrawMainMenuBar(SPluginContext* pPluginCtx, ImGuiID dockspaceId, CFlyCamera& camera)
{
    SModalState& modal = m_Ui.m_Modal;

    if (ImGui::BeginMainMenuBar())
    {
        if (ImGui::BeginMenu(lang.Word("file")))
        {
            m_pPluginManager->DrawUiRegion(UI_MENU_FILE, *pPluginCtx);

            if (ImGui::MenuItem(lang.Word("new_scene_ellipsis")))
            {
                camera.ReleaseCapture();
                const std::string selectedFile = CSceneFileService::BrowseSceneSavePath("new_scene.json");
                if (!selectedFile.empty())
                {
                    CreateNewScene(std::filesystem::path(selectedFile), true);
                }
            }

            if (ImGui::BeginMenu(lang.Word("open_scene")))
            {
                const std::vector<std::string> vSceneFiles = CProjectService::GetSceneFiles(m_ProjectPath);
                std::error_code activeEc;
                const std::filesystem::path normalizedActive = m_ActiveScenePath.empty()
                    ? std::filesystem::path()
                    : std::filesystem::weakly_canonical(m_ActiveScenePath, activeEc);

                for (const std::string& sceneRelPath : vSceneFiles)
                {
                    const std::filesystem::path fullScenePath = std::filesystem::path(m_ProjectPath) / sceneRelPath;
                    std::error_code candEc;
                    const std::filesystem::path normalizedCandidate =
                        std::filesystem::weakly_canonical(fullScenePath, candEc);
                    const bool isCurrent =
                        !normalizedActive.empty() && !candEc && normalizedCandidate == normalizedActive;
                    if (ImGui::MenuItem(sceneRelPath.c_str(), nullptr, isCurrent))
                    {
                        OpenScene(fullScenePath);
                    }
                }

                if (!vSceneFiles.empty())
                {
                    ImGui::Separator();
                }

                if (ImGui::MenuItem(lang.Word("browse_ellipsis")))
                {
                    camera.ReleaseCapture();
                    const std::string selectedFile = CDesktopIntegration::OpenFileDialog(
                        "Scene JSON", "Scene JSON (*.json)\0*.json\0All Files (*.*)\0*.*\0");
                    if (!selectedFile.empty())
                    {
                        OpenScene(std::filesystem::path(selectedFile));
                    }
                }

                ImGui::EndMenu();
            }

            ImGui::Separator();

            if (ImGui::MenuItem(lang.Word("save"), "Ctrl+S"))
            {
                SaveActiveScene();
            }
            if (ImGui::MenuItem(lang.Word("save_as"), "Ctrl+Shift+S"))
            {
                CSceneFileService::SaveAs(*this);
            }
            ImGui::Separator();
            if (ImGui::MenuItem(lang.Word("build_settings_ellipsis")))
            {
                m_BuildSettingsError.clear();
                if (!CProjectService::LoadBuildSettings(m_ProjectPath, m_BuildSettings))
                {
                    m_BuildSettingsError = lang.Word("build_settings_load_error");
                }
                m_vBuildSettingsSceneFiles = CProjectService::GetSceneFiles(m_ProjectPath);
                camera.ReleaseCapture();
                m_ShowBuildSettings = true;
                m_BuildSettingsModalOpen = true;
            }
            ImGui::BeginDisabled(m_BuildInProgress);
            if (ImGui::MenuItem(lang.Word("build")))
            {
                camera.ReleaseCapture();
                StartBuild(false);
            }
            if (ImGui::MenuItem(lang.Word("build_and_run")))
            {
                camera.ReleaseCapture();
                StartBuild(true);
            }
            ImGui::EndDisabled();
            ImGui::Separator();
            if (ImGui::MenuItem(lang.Word("exit")))
            {
                if (m_Preferences.m_ConfirmExit && m_SceneDirty)
                {
                    modal.m_ShowExitConfirmation = true;
                }
                else
                {
                    m_ForceExit = true;
                    RequestWindowClose();
                }
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu(lang.Word("edit")))
        {
            m_pPluginManager->DrawUiRegion(UI_MENU_EDIT, *pPluginCtx);

            const std::string undoLabel = m_UndoStack.empty()
                ? std::string(lang.Word("undo"))
                : (std::string(lang.Word("undo")) + " (" + std::to_string(m_UndoStack.size()) + ")");
            if (ImGui::MenuItem(undoLabel.c_str(), "Ctrl+Z", false, !m_UndoStack.empty()))
            {
                Undo();
            }
            const std::string redoLabel = m_RedoStack.empty()
                ? std::string(lang.Word("redo"))
                : (std::string(lang.Word("redo")) + " (" + std::to_string(m_RedoStack.size()) + ")");
            if (ImGui::MenuItem(redoLabel.c_str(), "Ctrl+Y", false, !m_RedoStack.empty()))
            {
                Redo();
            }

            ImGui::Separator();

            CEntity* pEntity = m_Scene.GetSelected();
            if (ImGui::MenuItem(lang.Word("copy"), "Ctrl+C", false, pEntity != nullptr))
            {
                CEntityClipboard::Copy(*this);
            }

            if (ImGui::MenuItem(lang.Word("paste"), "Ctrl+V", false, CEntityClipboard::HasContent(*this)))
            {
                CEntityClipboard::Paste(*this);
            }

            const bool hasSelection = pEntity != nullptr || !m_Scene.m_vSelectedEntities.empty();
            if (ImGui::MenuItem(lang.Word("duplicate"), "Ctrl+D", false, hasSelection))
            {
                CSceneEntityCommands::DuplicateSelection(*this);
            }

            if (ImGui::MenuItem(lang.Word("group_selected"), "Ctrl+G", false, hasSelection))
            {
                CSceneEntityCommands::GroupSelection(*this);
            }

            ImGui::Separator();

            if (ImGui::MenuItem(lang.Word("delete"), "Del", false, hasSelection))
            {
                CSceneEntityCommands::DeleteSelection(*this);
            }

            ImGui::Separator();
            if (ImGui::MenuItem(lang.Word("project_settings_ellipsis")))
            {
                m_ProjectSettingsError.clear();
                if (!CProjectService::LoadBuildSettings(m_ProjectPath, m_BuildSettings))
                {
                    m_ProjectSettingsError = lang.Word("project_settings_load_error");
                }
                camera.ReleaseCapture();
                m_ShowProjectSettings = true;
            }
            if (ImGui::MenuItem(lang.Word("preferences")))
            {
                camera.ReleaseCapture();
                modal.m_ShowPreferences = true;
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu(lang.Word("layout")))
        {
            if (ImGui::MenuItem(lang.Word("reset_layout")))
            {
                CEditorLayout::Reset(dockspaceId, *this);
            }
            ImGui::Separator();
            ImGui::MenuItem(lang.Word("hierarchy"), nullptr, &m_Preferences.m_ShowHierarchy);
            ImGui::MenuItem(lang.Word("inspector"), nullptr, &m_Preferences.m_ShowInspector);
            ImGui::MenuItem(lang.Word("assets"), nullptr, &m_Preferences.m_ShowAssets);
            ImGui::MenuItem(lang.Word("scene"), nullptr, &m_Preferences.m_ShowScene);
            ImGui::MenuItem(lang.Word("game"), nullptr, &m_ShowGameView);
            ImGui::MenuItem(lang.Word("console"), nullptr, &m_ShowConsole);
            ImGui::MenuItem(lang.Word("profiler"), nullptr, &m_ShowProfiler);
            ImGui::MenuItem(lang.Word("animator"), nullptr, &m_Ui.m_AnimatorWindow.m_Visible);
            ImGui::MenuItem(lang.Word("animation"), nullptr, &m_Ui.m_AnimationWindow.m_Visible);
            ImGui::MenuItem(lang.Word("build_console"), nullptr, &m_ShowBuildConsole);
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu(lang.Word("create")))
        {
            if (ImGui::MenuItem(lang.Word("create_empty"), "Ctrl+Shift+N"))
            {
                CreateEmptyEntity(-1);
            }
            ImGui::Separator();
            for (auto& asset : m_Assets.Models())
            {
                if (!asset.m_IsProcedural)
                {
                    continue;
                }
                if (ImGui::MenuItem(asset.m_Name.c_str()))
                {
                    SaveState();
                    CEntity created = CEntityFactory::FromAsset(m_Scene, asset);
                    const CMeshComponent* pCreatedMesh = created.GetMeshComponent();
                    if (pCreatedMesh && HasValidModelData(pCreatedMesh->m_Model))
                    {
                        m_Scene.m_vEntities.push_back(std::move(created));
                        const int entityIndex = static_cast<int>(m_Scene.m_vEntities.size()) - 1;
                        DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
                        m_Scene.SelectEntity(entityIndex, false);
                    }
                }
            }
            DrawCreate2DObjectMenu(-1);
            ImGui::Separator();
            if (ImGui::MenuItem(lang.Word("light")))
            {
                SaveState();
                CEntity created = CEntityFactory::Light(m_Scene, -1);
                m_Scene.m_vEntities.push_back(std::move(created));
                const int entityIndex = static_cast<int>(m_Scene.m_vEntities.size()) - 1;
                DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
                m_Scene.SelectEntity(entityIndex, false);
            }
            if (ImGui::MenuItem(lang.Word("particle_system")))
            {
                SaveState();
                CEntity created = CEntityFactory::ParticleSystem(m_Scene, -1);
                m_Scene.m_vEntities.push_back(std::move(created));
                const int entityIndex = static_cast<int>(m_Scene.m_vEntities.size()) - 1;
                DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
                m_Scene.SelectEntity(entityIndex, false);
            }
            if (ImGui::MenuItem(lang.Word("camera")))
            {
                AddCreatedCamera(-1);
            }
            ImGui::Separator();
            if (ImGui::BeginMenu(lang.Word("ui")))
            {
                DrawCreateUiMenuItems(-1, m_Scene.m_Selected);
                ImGui::Separator();
                auto createUiEntity = [this](EGuiWidgetType type)
                {
                    SaveState();
                    CEntity created = CEntityFactory::UiWidget(m_Scene, type, -1);
                    m_Scene.m_vEntities.push_back(std::move(created));
                    const int entityIndex = static_cast<int>(m_Scene.m_vEntities.size()) - 1;
                    DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
                    m_Scene.SelectEntity(entityIndex, false);
                };
                if (ImGui::MenuItem(lang.Word("input_field")))
                {
                    createUiEntity(EGuiWidgetType::INPUT_FIELD);
                }
                if (ImGui::MenuItem(lang.Word("dropdown")))
                {
                    createUiEntity(EGuiWidgetType::COMBO);
                }
                ImGui::EndMenu();
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu(lang.Word("help")))
        {
            m_pPluginManager->DrawUiRegion(UI_MENU_HELP, *pPluginCtx);

            if (ImGui::MenuItem(lang.Word("about")))
            {
                m_Ui.m_Layout.m_ShowAboutWindow = true;
            }
            ImGui::EndMenu();
        }

        DrawUpdateMenu();
        ImGui::EndMainMenuBar();
    }
}

void CEditor::DrawUpdateMenu()
{
    if (!m_pUpdateNotice)
    {
        return;
    }
    m_pUpdateNotice->Poll();
    if (!m_pUpdateNotice->HasUpdate(m_Preferences))
    {
        return;
    }

    const quark::SUpdateInfo& info = m_pUpdateNotice->Info();
    const std::string label =
        std::string(lang.Word("update_available_short")) + " " + info.m_LatestVersion + "##editor_update_menu";
    const ImGuiStyle& style = ImGui::GetStyle();
    const float labelWidth = ImGui::CalcTextSize(label.c_str(), nullptr, true).x + style.FramePadding.x * 2.0f;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - labelWidth - style.ItemSpacing.x));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.72f, 1.0f, 1.0f));
    const bool open = ImGui::BeginMenu(label.c_str());
    ImGui::PopStyleColor();
    if (!open)
    {
        return;
    }
    ImGui::TextDisabled("%s -> %s", info.m_CurrentVersion.c_str(), info.m_LatestVersion.c_str());
    ImGui::Separator();
    if (ImGui::MenuItem(lang.Word("update_release_notes")))
    {
        m_pUpdateNotice->OpenChangelog();
    }
    if (!m_pUpdateNotice->DownloadUrl().empty() && ImGui::MenuItem(lang.Word("update_download")))
    {
        m_pUpdateNotice->OpenDownload();
    }
    ImGui::Separator();
    if (ImGui::MenuItem(lang.Word("update_skip_version")))
    {
        m_pUpdateNotice->Skip(m_Preferences);
    }
    ImGui::EndMenu();
}

void CEditor::DrawTopToolbar(CFlyCamera& camera)
{
    ImGuiViewport* pViewport = ImGui::GetMainViewport();
    if (pViewport == nullptr)
    {
        return;
    }

    constexpr float TOOLBAR_HEIGHT = 34.0f;
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 5.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(3.0f, 0.0f));
    if (ImGui::BeginViewportSideBar("##main_toolbar", pViewport, ImGuiDir_Up, TOOLBAR_HEIGHT, flags))
    {
        const ImVec2 toolButtonSize(30.0f, 24.0f);

        auto drawGizmoButton = [&](const char* pId, const char* pTooltip, ImGuizmo::OPERATION op, int iconKind)
        {
            const bool active = (m_Ui.m_MeshEdit.m_GizmoMode == op);
            if (active)
            {
                CThemeManager::PushAccentButton();
            }
            if (ImGui::Button(pId, toolButtonSize))
            {
                m_Ui.m_MeshEdit.m_GizmoMode = op;
            }
            if (active)
            {
                CThemeManager::PopVariant();
            }

            const ImVec2 pMin = ImGui::GetItemRectMin();
            const ImVec2 pMax = ImGui::GetItemRectMax();
            const float cx = std::floor((pMin.x + pMax.x) * 0.5f);
            const float cy = std::floor((pMin.y + pMax.y) * 0.5f);
            const ImVec2 center(cx + 0.5f, cy + 0.5f);
            ImDrawList* pDraw = ImGui::GetWindowDrawList();
            const ImU32 iconCol = ImGui::GetColorU32(ImGuiCol_Text);

            auto addCwTriangle = [&](const ImVec2& a, const ImVec2& b, const ImVec2& c)
            {
                const float cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
                if (cross < 0.0f)
                {
                    pDraw->AddTriangleFilled(a, c, b, iconCol);
                }
                else
                {
                    pDraw->AddTriangleFilled(a, b, c, iconCol);
                }
            };

            if (iconKind == 0)
            {
                pDraw->AddRectFilled(ImVec2(cx - 5.0f, cy - 1.0f), ImVec2(cx + 5.0f, cy + 1.0f), iconCol);
                pDraw->AddRectFilled(ImVec2(cx - 1.0f, cy - 5.0f), ImVec2(cx + 1.0f, cy + 5.0f), iconCol);
                addCwTriangle(ImVec2(cx + 8.0f, cy), ImVec2(cx + 4.5f, cy - 3.0f), ImVec2(cx + 4.5f, cy + 3.0f));
                addCwTriangle(ImVec2(cx - 8.0f, cy), ImVec2(cx - 4.5f, cy - 3.0f), ImVec2(cx - 4.5f, cy + 3.0f));
                addCwTriangle(ImVec2(cx, cy - 8.0f), ImVec2(cx - 3.0f, cy - 4.5f), ImVec2(cx + 3.0f, cy - 4.5f));
                addCwTriangle(ImVec2(cx, cy + 8.0f), ImVec2(cx - 3.0f, cy + 4.5f), ImVec2(cx + 3.0f, cy + 4.5f));
            }
            else if (iconKind == 1)
            {
                constexpr float PI_F = 3.14159265f;
                const float r = 5.8f;

                pDraw->PathClear();
                pDraw->PathArcTo(center, r, -PI_F * 0.85f, -PI_F * 0.12f, 12);
                pDraw->PathStroke(iconCol, 1.5f);
                const float a1 = -PI_F * 0.12f;
                const ImVec2 tip1(center.x + std::cos(a1) * r, center.y + std::sin(a1) * r);
                addCwTriangle(ImVec2(tip1.x + 1.0f, tip1.y + 1.2f), ImVec2(tip1.x - 3.2f, tip1.y - 0.4f),
                              ImVec2(tip1.x + 0.4f, tip1.y - 3.2f));

                pDraw->PathClear();
                pDraw->PathArcTo(center, r, PI_F * 0.15f, PI_F * 0.88f, 12);
                pDraw->PathStroke(iconCol, 1.5f);
                const float a2 = PI_F * 0.88f;
                const ImVec2 tip2(center.x + std::cos(a2) * r, center.y + std::sin(a2) * r);
                addCwTriangle(ImVec2(tip2.x - 1.0f, tip2.y - 1.2f), ImVec2(tip2.x + 3.2f, tip2.y + 0.4f),
                              ImVec2(tip2.x - 0.4f, tip2.y + 3.2f));
            }
            else
            {
                pDraw->AddRectFilled(ImVec2(cx - 6.0f, cy + 2.0f), ImVec2(cx - 2.0f, cy + 6.0f), iconCol);
                pDraw->AddLine(ImVec2(cx - 3.0f, cy + 3.0f), ImVec2(cx + 3.5f, cy - 3.5f), iconCol, 1.6f);
                addCwTriangle(ImVec2(cx + 6.0f, cy - 6.0f), ImVec2(cx + 1.0f, cy - 5.5f), ImVec2(cx + 5.5f, cy - 1.0f));
            }

            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", pTooltip);
            }
        };

        drawGizmoButton("##gizmo_translate", lang.Word("position"), ImGuizmo::TRANSLATE, 0);
        ImGui::SameLine();
        drawGizmoButton("##gizmo_rotate", lang.Word("rotation"), ImGuizmo::ROTATE, 1);
        ImGui::SameLine();
        drawGizmoButton("##gizmo_scale", lang.Word("scale"), ImGuizmo::SCALE, 2);

        const float transportBtnWidth = 34.0f;
        const bool showRestore = !m_IsPlaying && m_PlayModeSnapshot.has_value();
        const float restoreWidth = showRestore ? (ImGui::CalcTextSize(lang.Word("restore")).x + 16.0f) : 0.0f;
        const float centerGroupWidth = transportBtnWidth * 3.0f + 6.0f + (showRestore ? (restoreWidth + 6.0f) : 0.0f);
        const float centerX = (ImGui::GetWindowWidth() - centerGroupWidth) * 0.5f;
        if (centerX > ImGui::GetCursorPosX() + 12.0f)
        {
            ImGui::SameLine();
            ImGui::SetCursorPosX(centerX);
        }
        else
        {
            ImGui::SameLine(0.0f, 16.0f);
        }

        if (m_IsPlaying)
        {
            CThemeManager::PushAccentButton();
            if (ImGui::Button("##toolbar_stop", ImVec2(transportBtnWidth, 24.0f)))
            {
                camera.ReleaseCapture();
                StopPlayMode();
            }
            CThemeManager::PopVariant();

            const ImVec2 pMin = ImGui::GetItemRectMin();
            const ImVec2 pMax = ImGui::GetItemRectMax();
            const float cx = std::floor((pMin.x + pMax.x) * 0.5f);
            const float cy = std::floor((pMin.y + pMax.y) * 0.5f);
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(cx - 5.0f, cy - 5.0f), ImVec2(cx + 5.0f, cy + 5.0f),
                                                      ImGui::GetColorU32(ImGuiCol_Text));
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", lang.Word("stop"));
            }
        }
        else
        {
            if (ImGui::Button("##toolbar_play", ImVec2(transportBtnWidth, 24.0f)))
            {
                if (camera.m_Active)
                {
                    camera.ReleaseCapture();
                }
                BeginPlayMode();
            }

            const ImVec2 pMin = ImGui::GetItemRectMin();
            const ImVec2 pMax = ImGui::GetItemRectMax();
            const float cx = std::floor((pMin.x + pMax.x) * 0.5f);
            const float cy = std::floor((pMin.y + pMax.y) * 0.5f);
            ImGui::GetWindowDrawList()->AddTriangleFilled(ImVec2(cx - 4.0f, cy - 5.5f), ImVec2(cx + 6.0f, cy),
                                                          ImVec2(cx - 4.0f, cy + 5.5f),
                                                          ImGui::GetColorU32(ImGuiCol_Text));
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", lang.Word("play"));
            }
        }

        ImGui::SameLine();
        const bool wasPaused = m_IsPaused;
        if (wasPaused)
        {
            CThemeManager::PushAccentButton();
        }
        if (ImGui::Button("##toolbar_pause", ImVec2(transportBtnWidth, 24.0f)))
        {
            m_IsPaused = !m_IsPaused;
            if (m_IsPaused && m_IsPlaying)
            {
                quark::script::CScriptEngine::Get().SetCursorLocked(false);
            }
        }
        if (wasPaused)
        {
            CThemeManager::PopVariant();
        }
        {
            const ImVec2 pMin = ImGui::GetItemRectMin();
            const ImVec2 pMax = ImGui::GetItemRectMax();
            const float cx = std::floor((pMin.x + pMax.x) * 0.5f);
            const float cy = std::floor((pMin.y + pMax.y) * 0.5f);
            const ImU32 iconCol = ImGui::GetColorU32(ImGuiCol_Text);
            ImDrawList* pDraw = ImGui::GetWindowDrawList();
            pDraw->AddRectFilled(ImVec2(cx - 4.0f, cy - 5.0f), ImVec2(cx - 1.0f, cy + 5.0f), iconCol);
            pDraw->AddRectFilled(ImVec2(cx + 1.0f, cy - 5.0f), ImVec2(cx + 4.0f, cy + 5.0f), iconCol);
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", lang.Word("pause"));
        }

        ImGui::SameLine();
        ImGui::BeginDisabled(!m_IsPlaying);
        if (ImGui::Button("##toolbar_step", ImVec2(transportBtnWidth, 24.0f)))
        {
            m_IsPaused = true;
            m_StepFrameRequested = true;
            quark::script::CScriptEngine::Get().SetCursorLocked(false);
        }
        {
            const ImVec2 pMin = ImGui::GetItemRectMin();
            const ImVec2 pMax = ImGui::GetItemRectMax();
            const float cx = std::floor((pMin.x + pMax.x) * 0.5f);
            const float cy = std::floor((pMin.y + pMax.y) * 0.5f);
            const ImU32 iconCol = ImGui::GetColorU32(m_IsPlaying ? ImGuiCol_Text : ImGuiCol_TextDisabled);
            ImDrawList* pDraw = ImGui::GetWindowDrawList();
            pDraw->AddTriangleFilled(ImVec2(cx - 5.0f, cy - 5.0f), ImVec2(cx + 2.0f, cy), ImVec2(cx - 5.0f, cy + 5.0f),
                                     iconCol);
            pDraw->AddRectFilled(ImVec2(cx + 3.0f, cy - 5.0f), ImVec2(cx + 5.0f, cy + 5.0f), iconCol);
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
            ImGui::SetTooltip("%s", lang.Word("step_frame"));
        }
        ImGui::EndDisabled();

        if (showRestore)
        {
            ImGui::SameLine(0.0f, 6.0f);
            if (ImGui::Button(lang.Word("restore"), ImVec2(restoreWidth, 24.0f)))
            {
                camera.ReleaseCapture();
                StopPlayMode();
            }
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void CEditor::DrawHierarchyPanel(SPluginContext* pPluginCtx)
{
    SModalState& modal = m_Ui.m_Modal;
    SHierarchyUiState& hierarchy = m_Ui.m_Hierarchy;

    ImGui::Begin(lang.Word("hierarchy"), &m_Preferences.m_ShowHierarchy);
    CPrefabStage::DrawHeader(*this);
    m_pPluginManager->DrawUiRegion(UI_HIERARCHY, *pPluginCtx);

    if (m_Scene.m_vSelectedEntities.empty() && m_Scene.m_Selected >= 0)
    {
        m_Scene.SelectEntity(m_Scene.m_Selected, false);
    }

    const bool hasSearch = hierarchy.m_aSearchBuffer[0] != '\0';
    const float clearBtnWidth = hasSearch
        ? (ImGui::CalcTextSize("X").x + ImGui::GetStyle().FramePadding.x * 2.0f + ImGui::GetStyle().ItemSpacing.x)
        : 0.0f;
    ImGui::SetNextItemWidth(std::max(60.0f, ImGui::GetContentRegionAvail().x - clearBtnWidth));
    ImGui::InputTextWithHint("##HierarchySearch", lang.Word("hierarchy_search_hint"), hierarchy.m_aSearchBuffer,
                             IM_ARRAYSIZE(hierarchy.m_aSearchBuffer));
    if (hasSearch)
    {
        ImGui::SameLine();
        if (ImGui::Button("X##ClearHierarchySearch"))
        {
            hierarchy.m_aSearchBuffer[0] = '\0';
        }
    }

    if (m_Scene.m_vSelectedEntities.size() > 1)
    {
        ImGui::TextDisabled("%d %s", static_cast<int>(m_Scene.m_vSelectedEntities.size()), lang.Word("selected_count"));
    }
    ImGui::Separator();

    hierarchy.m_vVisibleOrder.clear();
    BuildEntityChildIndex(m_Scene, hierarchy.m_vvChildrenByParent);
    HierarchyDrawEntityTree(-1);

    const ImVec2 hierarchySpace = ImGui::GetContentRegionAvail();
    if (hierarchySpace.x > 1.0f && hierarchySpace.y > 1.0f)
    {
        const ImVec2 dropMin = ImGui::GetCursorScreenPos();
        const ImRect dropZone(dropMin, ImVec2(dropMin.x + hierarchySpace.x, dropMin.y + hierarchySpace.y));
        if (ImGui::BeginDragDropTargetCustom(dropZone, ImGui::GetID("HierarchyRootDropZone")))
        {
            if (const ImGuiPayload* pPayload = ImGui::AcceptDragDropPayload("ENTITY_INDEX"))
            {
                if (pPayload->IsDelivery() && pPayload->DataSize == sizeof(int))
                {
                    const int droppedIndex = *static_cast<const int*>(pPayload->Data);
                    HierarchyReparentPayload(droppedIndex, -1);
                }
            }

            if (ImGui::IsDragDropPayloadBeingAccepted())
            {
                ImGui::GetWindowDrawList()->AddRect(dropZone.Min, dropZone.Max, IM_COL32(80, 180, 255, 255), 2.0f,
                                                    2.0f);
            }
            ImGui::EndDragDropTarget();
        }

        if (m_Ui.m_Layout.m_SceneAssetDragging &&
            std::filesystem::path(m_Ui.m_Layout.m_DraggedSceneAssetName).extension() == ".prefab" &&
            ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
        {
            ImGui::GetWindowDrawList()->AddRect(dropZone.Min, dropZone.Max, IM_COL32(80, 180, 255, 255), 2.0f, 2.0f);
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                SaveState();
                const std::vector<int> vCreatedIndices = CEntityFactory::InstantiatePrefab(
                    m_Scene, m_Assets, m_Ui.m_Layout.m_DraggedSceneAssetName, m_ComponentFactories, -1);
                if (!vCreatedIndices.empty())
                {
                    for (int createdIdx : vCreatedIndices)
                    {
                        DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, createdIdx);
                    }
                    m_Scene.SelectEntity(vCreatedIndices[0], false);
                }
                m_Ui.m_Layout.m_SceneAssetDragging = false;
                m_Ui.m_Layout.m_DraggedSceneAssetName.clear();
                m_Ui.m_Layout.m_DraggedSceneAssetPath.clear();
            }
        }
    }

    if (ImGui::BeginPopupContextWindow("HierarchyContext", ImGuiPopupFlags_NoOpenOverItems))
    {
        if (!m_Scene.m_vSelectedEntities.empty())
        {
            if (ImGui::MenuItem(lang.Word("group_selected"), "Ctrl+G"))
            {
                CSceneEntityCommands::GroupSelection(*this);
            }
            ImGui::Separator();
        }
        HierarchyDrawCreateMenu(-1);

        ImGui::EndPopup();
    }

    if (ImGui::BeginDragDropTarget())
    {
        if (const ImGuiPayload* pPayload = ImGui::AcceptDragDropPayload("ENTITY_INDEX"))
        {
            const int droppedIndex = *static_cast<const int*>(pPayload->Data);
            HierarchyReparentPayload(droppedIndex, -1);
        }
        ImGui::EndDragDropTarget();
    }

    if (modal.m_DeferredHierarchyDelete.m_pEditor == this &&
        (modal.m_DeferredHierarchyDelete.m_DeleteSelection || modal.m_DeferredHierarchyDelete.m_Index >= 0))
    {
        const int index = modal.m_DeferredHierarchyDelete.m_Index;
        const bool deleteSelection = modal.m_DeferredHierarchyDelete.m_DeleteSelection;
        modal.m_DeferredHierarchyDelete.m_pEditor = nullptr;
        modal.m_DeferredHierarchyDelete.m_Index = -1;
        modal.m_DeferredHierarchyDelete.m_DeleteSelection = false;
        if (deleteSelection)
        {
            CSceneEntityCommands::EraseSelection(*this);
        }
        else
        {
            CSceneEntityCommands::Erase(*this, index);
        }
    }
    ImGui::End();
}

void CEditor::HierarchyAcceptEntityDrop(int targetIndex)
{
    if (m_Ui.m_Layout.m_SceneAssetDragging &&
        std::filesystem::path(m_Ui.m_Layout.m_DraggedSceneAssetName).extension() == ".prefab" &&
        ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
    {
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                            IM_COL32(80, 180, 255, 255), 2.0f, 2.0f);
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        {
            SaveState();
            const std::vector<int> vCreatedIndices = CEntityFactory::InstantiatePrefab(
                m_Scene, m_Assets, m_Ui.m_Layout.m_DraggedSceneAssetName, m_ComponentFactories, targetIndex);
            if (!vCreatedIndices.empty())
            {
                for (int createdIdx : vCreatedIndices)
                {
                    DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, createdIdx);
                }
                m_Scene.SelectEntity(vCreatedIndices[0], false);
            }
            m_Ui.m_Layout.m_SceneAssetDragging = false;
            m_Ui.m_Layout.m_DraggedSceneAssetName.clear();
        }
    }

    if (!ImGui::BeginDragDropTarget())
    {
        return;
    }

    if (const ImGuiPayload* pPayload = ImGui::AcceptDragDropPayload("ENTITY_INDEX"))
    {
        if (pPayload->IsDelivery() && pPayload->DataSize == sizeof(int))
        {
            const int droppedIndex = *static_cast<const int*>(pPayload->Data);
            HierarchyReparentPayload(droppedIndex, targetIndex);
        }
    }

    if (ImGui::IsDragDropPayloadBeingAccepted())
    {
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                            IM_COL32(80, 180, 255, 255), 2.0f, 2.0f);
    }

    ImGui::EndDragDropTarget();
}

void CEditor::CreateEmptyEntity(int parentIndex)
{
    SaveState();
    CEntity entity = CEntityFactory::Empty(m_Scene, parentIndex);
    m_Scene.m_vEntities.push_back(std::move(entity));
    const int entityIndex = static_cast<int>(m_Scene.m_vEntities.size()) - 1;
    m_Scene.MarkHierarchyDirty();
    DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
    m_Scene.SelectEntity(entityIndex, false);
    m_SceneDirty = true;
}

void CEditor::HierarchyDrawCreateMenu(int parentIndex)
{
    if (ImGui::MenuItem(lang.Word("create_empty")))
    {
        CreateEmptyEntity(parentIndex);
    }
    if (ImGui::BeginMenu(lang.Word("create")))
    {
        for (int assetIndex = 0; assetIndex < static_cast<int>(m_Assets.ModelCount()); assetIndex++)
        {
            auto& asset = *m_Assets.ModelByIndex(assetIndex);
            const std::string label = asset.m_Name + "##create_" + std::to_string(assetIndex);
            if (ImGui::MenuItem(label.c_str()))
            {
                SaveState();
                CEntity entity = CEntityFactory::FromAsset(m_Scene, asset);
                const CMeshComponent* pMesh = entity.GetMeshComponent();
                if (!pMesh || !HasValidModelData(pMesh->m_Model))
                {
                    continue;
                }
                entity.m_ParentId = parentIndex;
                m_Scene.m_vEntities.push_back(std::move(entity));
                const int entityIndex = static_cast<int>(m_Scene.m_vEntities.size()) - 1;
                DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
                m_Scene.SelectEntity(entityIndex, false);
            }
        }
        DrawCreate2DObjectMenu(parentIndex);
        ImGui::Separator();
        if (ImGui::MenuItem(lang.Word("light")))
        {
            SaveState();
            CEntity entity = CEntityFactory::Light(m_Scene, parentIndex);
            m_Scene.m_vEntities.push_back(std::move(entity));
            const int entityIndex = static_cast<int>(m_Scene.m_vEntities.size()) - 1;
            DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
            m_Scene.SelectEntity(entityIndex, false);
        }
        if (ImGui::MenuItem(lang.Word("particle_system")))
        {
            SaveState();
            CEntity entity = CEntityFactory::ParticleSystem(m_Scene, parentIndex);
            m_Scene.m_vEntities.push_back(std::move(entity));
            const int entityIndex = static_cast<int>(m_Scene.m_vEntities.size()) - 1;
            DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
            m_Scene.SelectEntity(entityIndex, false);
        }
        if (ImGui::MenuItem(lang.Word("camera")))
        {
            AddCreatedCamera(parentIndex);
        }
        ImGui::Separator();
        if (ImGui::BeginMenu(lang.Word("ui")))
        {
            DrawCreateUiMenuItems(parentIndex, parentIndex);
            ImGui::Separator();
            auto createUiEntity = [this, parentIndex](EGuiWidgetType type)
            {
                SaveState();
                CEntity entity = CEntityFactory::UiWidget(m_Scene, type, parentIndex);
                m_Scene.m_vEntities.push_back(std::move(entity));
                const int entityIndex = static_cast<int>(m_Scene.m_vEntities.size()) - 1;
                DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
                m_Scene.SelectEntity(entityIndex, false);
            };
            if (ImGui::MenuItem(lang.Word("input_field")))
            {
                createUiEntity(EGuiWidgetType::INPUT_FIELD);
            }
            if (ImGui::MenuItem(lang.Word("dropdown")))
            {
                createUiEntity(EGuiWidgetType::COMBO);
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem(lang.Word("create_group")))
    {
        SaveState();
        CreateGroup(m_Scene, "Group", parentIndex);
    }
}

void CEditor::HierarchySelectRange(int targetIndex, bool additive)
{
    const auto& vOrder = m_Ui.m_Hierarchy.m_vVisibleOrder;
    const int anchor = m_Ui.m_Hierarchy.m_SelectionAnchorIndex;

    auto itAnchor = std::find(vOrder.begin(), vOrder.end(), anchor);
    auto itTarget = std::find(vOrder.begin(), vOrder.end(), targetIndex);

    if (itAnchor == vOrder.end() || itTarget == vOrder.end())
    {
        m_Scene.SelectEntity(targetIndex, additive);
        m_Ui.m_Hierarchy.m_SelectionAnchorIndex = targetIndex;
        return;
    }

    if (itAnchor > itTarget)
    {
        std::swap(itAnchor, itTarget);
    }

    if (!additive)
    {
        m_Scene.m_vSelectedEntities.clear();
    }

    for (auto it = itAnchor; it <= itTarget; ++it)
    {
        const int idx = *it;
        if (!m_Scene.IsSelected(idx))
        {
            m_Scene.m_vSelectedEntities.push_back(idx);
        }
    }
    m_Scene.m_Selected = targetIndex;
}

void CEditor::HierarchyHandleItemClick(int entityIndex)
{
    const ImGuiIO& io = ImGui::GetIO();
    if (io.KeyShift && m_Ui.m_Hierarchy.m_SelectionAnchorIndex >= 0)
    {
        HierarchySelectRange(entityIndex, io.KeyCtrl);
    }
    else
    {
        m_Scene.SelectEntity(entityIndex, io.KeyCtrl);
        m_Ui.m_Hierarchy.m_SelectionAnchorIndex = entityIndex;
    }
}

bool CEditor::HierarchyEntityMatchesFilter(int entityIndex) const
{
    const char* pRaw = m_Ui.m_Hierarchy.m_aSearchBuffer;
    if (!pRaw || pRaw[0] == '\0')
    {
        return true;
    }
    if (entityIndex < 0 || entityIndex >= static_cast<int>(m_Scene.m_vEntities.size()))
    {
        return false;
    }

    auto toLowerCopy = [](const std::string& input) -> std::string
    {
        std::string out = input;
        std::transform(out.begin(), out.end(), out.begin(),
                       [](unsigned char c)
                       {
                           return static_cast<char>(std::tolower(c));
                       });
        return out;
    };

    std::string query = toLowerCopy(pRaw);
    while (!query.empty() && std::isspace(static_cast<unsigned char>(query.front())))
    {
        query.erase(query.begin());
    }
    while (!query.empty() && std::isspace(static_cast<unsigned char>(query.back())))
    {
        query.pop_back();
    }
    if (query.empty())
    {
        return true;
    }

    bool tagOnly = false;
    if (query.rfind("tag:", 0) == 0)
    {
        tagOnly = true;
        query = query.substr(4);
    }
    else if (query.rfind("t:", 0) == 0)
    {
        tagOnly = true;
        query = query.substr(2);
    }

    while (!query.empty() && std::isspace(static_cast<unsigned char>(query.front())))
    {
        query.erase(query.begin());
    }
    if (query.empty())
    {
        return true;
    }

    const CEntity& entity = m_Scene.m_vEntities[entityIndex];
    if (!tagOnly)
    {
        if (toLowerCopy(entity.m_Name).find(query) != std::string::npos)
        {
            return true;
        }
    }

    for (const std::string& tag : entity.m_vTags)
    {
        if (toLowerCopy(tag).find(query) != std::string::npos)
        {
            return true;
        }
    }

    return false;
}

bool CEditor::HierarchySubtreeMatchesFilter(int entityIndex) const
{
    if (HierarchyEntityMatchesFilter(entityIndex))
    {
        return true;
    }

    for (int childIndex : HierarchyChildren(entityIndex))
    {
        if (HierarchySubtreeMatchesFilter(childIndex))
        {
            return true;
        }
    }
    return false;
}

const std::vector<int>& CEditor::HierarchyChildren(int parentId) const
{
    static const std::vector<int> s_vNoChildren;
    const std::vector<std::vector<int>>& vvChildrenByParent = m_Ui.m_Hierarchy.m_vvChildrenByParent;
    const size_t slot = static_cast<size_t>(parentId + 1);
    if (parentId < -1 || slot >= vvChildrenByParent.size())
    {
        return s_vNoChildren;
    }
    return vvChildrenByParent[slot];
}

void CEditor::HierarchyReparentPayload(int droppedIndex, int targetParentIndex)
{
    if (droppedIndex < 0 || droppedIndex >= static_cast<int>(m_Scene.m_vEntities.size()))
    {
        return;
    }

    std::vector<int> vToMove;
    if (m_Scene.IsSelected(droppedIndex) && m_Scene.m_vSelectedEntities.size() > 1)
    {
        vToMove = CSceneEntityCommands::GetRootSelectedIndices(m_Scene);
    }
    else
    {
        vToMove.push_back(droppedIndex);
    }

    auto isDescendantOf = [this](int candidate, int ancestor) -> bool
    {
        int cursor = candidate;
        int guard = 0;
        while (cursor >= 0 && cursor < static_cast<int>(m_Scene.m_vEntities.size()) && guard++ < 128)
        {
            if (cursor == ancestor)
            {
                return true;
            }
            cursor = m_Scene.m_vEntities[cursor].m_ParentId;
        }
        return false;
    };

    std::vector<int> vValidMoves;
    for (int idx : vToMove)
    {
        if (idx == targetParentIndex || m_Scene.m_vEntities[idx].m_ParentId == targetParentIndex)
        {
            continue;
        }
        if (targetParentIndex >= 0 && isDescendantOf(targetParentIndex, idx))
        {
            continue;
        }
        vValidMoves.push_back(idx);
    }

    if (vValidMoves.empty())
    {
        return;
    }

    std::vector<int> vChanged = vValidMoves;
    vChanged.push_back(targetParentIndex);
    SaveStateFor(vChanged);
    for (int idx : vValidMoves)
    {
        MoveEntityToParent(m_Scene, idx, targetParentIndex);
    }
    m_SceneDirty = true;
    RequestSceneRedraw();
}

namespace
{
    bool IsEntityInPrefabInstance(const CScene& scene, int entityIndex)
    {
        int cursor = entityIndex;
        int depth = 0;
        while (cursor >= 0 && cursor < static_cast<int>(scene.m_vEntities.size()) && depth++ < 64)
        {
            if (!scene.m_vEntities[cursor].m_PrefabPath.empty())
            {
                return true;
            }
            cursor = scene.m_vEntities[cursor].m_ParentId;
        }
        return false;
    }
} // anonymous

void CEditor::HierarchyDrawEntityItem(int entityIndex, bool dimText)
{
    CEntity& entity = m_Scene.m_vEntities[entityIndex];
    const bool selected = m_Scene.IsSelected(entityIndex);
    const bool isPrefab = IsEntityInPrefabInstance(m_Scene, entityIndex);

    ImGui::PushID(entityIndex);
    bool pushedTextColor = false;
    if (dimText)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        pushedTextColor = true;
    }
    else if (isPrefab)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.78f, 1.0f, 1.0f));
        pushedTextColor = true;
    }

    if (m_Ui.m_MeshEdit.m_RenamingIndex == entityIndex)
    {
        if (pushedTextColor)
        {
            ImGui::PopStyleColor();
        }
        HierarchyDrawRenameField(entityIndex);
        ImGui::PopID();
        return;
    }

    if (ImGui::Selectable(entity.m_Name.c_str(), selected))
    {
        HierarchyHandleItemClick(entityIndex);
    }

    if (pushedTextColor)
    {
        ImGui::PopStyleColor();
    }

    if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !selected)
    {
        m_Scene.SelectEntity(entityIndex, false);
        m_Ui.m_Hierarchy.m_SelectionAnchorIndex = entityIndex;
    }

    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None))
    {
        ImGui::SetDragDropPayload("ENTITY_INDEX", &entityIndex, sizeof(int));
        if (selected && m_Scene.m_vSelectedEntities.size() > 1)
        {
            ImGui::Text("%s (+%d)", entity.m_Name.c_str(), static_cast<int>(m_Scene.m_vSelectedEntities.size()) - 1);
        }
        else
        {
            ImGui::Text("%s", entity.m_Name.c_str());
        }
        ImGui::EndDragDropSource();
    }

    HierarchyAcceptEntityDrop(entityIndex);

    if (ImGui::BeginPopupContextItem(TextFormat("context_%d", entity.m_Id)))
    {
        const bool multiSelected = m_Scene.IsSelected(entityIndex) && m_Scene.m_vSelectedEntities.size() > 1;
        if (ImGui::MenuItem(lang.Word("delete")))
        {
            SaveState();

            m_Ui.m_Modal.m_DeferredHierarchyDelete.m_pEditor = this;
            m_Ui.m_Modal.m_DeferredHierarchyDelete.m_Index = entityIndex;
            m_Ui.m_Modal.m_DeferredHierarchyDelete.m_DeleteSelection = multiSelected;

            ImGui::EndPopup();
            ImGui::PopID();
            return;
        }

        if (!multiSelected && ImGui::MenuItem(lang.Word("rename"), "F2"))
        {
            BeginEntityRename(entityIndex);
        }

        if (ImGui::MenuItem(lang.Word("duplicate")))
        {
            if (multiSelected)
            {
                CSceneEntityCommands::DuplicateSelection(*this);
            }
            else
            {
                CSceneEntityCommands::Duplicate(*this, &entity);
            }
        }

        if (ImGui::MenuItem(lang.Word("group_selected"), "Ctrl+G"))
        {
            if (!m_Scene.IsSelected(entityIndex))
            {
                m_Scene.SelectEntity(entityIndex, false);
            }
            CSceneEntityCommands::GroupSelection(*this);
        }

        if (!multiSelected && ImGui::MenuItem(lang.Word("save_prefab")))
        {
            const std::filesystem::path targetDir =
                !m_CurrentAssetPath.empty() ? m_CurrentAssetPath : (std::filesystem::path(m_ProjectPath) / "resources");
            std::filesystem::path savedPath;
            if (CEntityFactory::SavePrefab(m_Scene, entityIndex, targetDir, &savedPath))
            {
                m_Ui.m_AssetBrowser.m_AssetListCacheDirty = true;
                m_Assets.RequestRefresh(m_ProjectPath);
                const std::string status = "Saved prefab: " + savedPath.filename().string();
                SetStatusMessage(status.c_str());
            }
        }

        ImGui::Separator();
        HierarchyDrawCreateMenu(entityIndex);

        ImGui::EndPopup();
    }

    ImGui::PopID();
}

void CEditor::HierarchyDrawEntityTree(int parentId)
{
    const bool filterActive = m_Ui.m_Hierarchy.m_aSearchBuffer[0] != '\0';
    for (int childIndex : HierarchyChildren(parentId))
    {
        if (childIndex >= static_cast<int>(m_Scene.m_vEntities.size()))
        {
            continue;
        }
        if (filterActive && !HierarchySubtreeMatchesFilter(childIndex))
        {
            continue;
        }

        const bool directMatch = !filterActive || HierarchyEntityMatchesFilter(childIndex);
        m_Ui.m_Hierarchy.m_vVisibleOrder.push_back(childIndex);

        CEntity& child = m_Scene.m_vEntities[childIndex];

        if (child.m_IsGroup)
        {
            ImGuiTreeNodeFlags flags =
                ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow;
            if (m_Scene.IsSelected(childIndex))
            {
                flags |= ImGuiTreeNodeFlags_Selected;
            }
            if (filterActive)
            {
                ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            }

            const bool isPrefab = IsEntityInPrefabInstance(m_Scene, childIndex);
            bool pushedTextColor = false;
            if (!directMatch)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                pushedTextColor = true;
            }
            else if (isPrefab)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.78f, 1.0f, 1.0f));
                pushedTextColor = true;
            }
            const bool renaming = m_Ui.m_MeshEdit.m_RenamingIndex == childIndex;
            const std::string nodeLabel = renaming ? std::string("##GroupRename") : child.m_Name;
            const bool open = ImGui::TreeNodeEx(nodeLabel.c_str(), flags);
            if (pushedTextColor)
            {
                ImGui::PopStyleColor();
            }
            if (renaming)
            {
                ImGui::SameLine();
                ImGui::PushID(childIndex);
                HierarchyDrawRenameField(childIndex);
                ImGui::PopID();
                if (open)
                {
                    HierarchyDrawEntityTree(childIndex);
                    ImGui::TreePop();
                }
                continue;
            }

            if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !m_Scene.IsSelected(childIndex))
            {
                m_Scene.SelectEntity(childIndex, false);
                m_Ui.m_Hierarchy.m_SelectionAnchorIndex = childIndex;
            }

            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_None))
            {
                ImGui::SetDragDropPayload("ENTITY_INDEX", &childIndex, sizeof(int));
                if (m_Scene.IsSelected(childIndex) && m_Scene.m_vSelectedEntities.size() > 1)
                {
                    ImGui::Text("%s (+%d)", child.m_Name.c_str(),
                                static_cast<int>(m_Scene.m_vSelectedEntities.size()) - 1);
                }
                else
                {
                    ImGui::Text("%s", child.m_Name.c_str());
                }
                ImGui::EndDragDropSource();
            }

            HierarchyAcceptEntityDrop(childIndex);

            if (ImGui::BeginPopupContextItem(TextFormat("group_context_%d", child.m_Id)))
            {
                const bool multiSelected = m_Scene.IsSelected(childIndex) && m_Scene.m_vSelectedEntities.size() > 1;
                if (ImGui::MenuItem(lang.Word("delete")))
                {
                    SaveState();
                    m_Ui.m_Modal.m_DeferredHierarchyDelete.m_pEditor = this;
                    m_Ui.m_Modal.m_DeferredHierarchyDelete.m_Index = childIndex;
                    m_Ui.m_Modal.m_DeferredHierarchyDelete.m_DeleteSelection = multiSelected;
                    ImGui::EndPopup();
                    if (open)
                    {
                        ImGui::TreePop();
                    }
                    return;
                }

                if (!multiSelected && ImGui::MenuItem(lang.Word("rename"), "F2"))
                {
                    BeginEntityRename(childIndex);
                }

                if (ImGui::MenuItem(lang.Word("duplicate")))
                {
                    if (multiSelected)
                    {
                        CSceneEntityCommands::DuplicateSelection(*this);
                    }
                    else
                    {
                        CSceneEntityCommands::Duplicate(*this, &child);
                    }
                }

                if (ImGui::MenuItem(lang.Word("group_selected"), "Ctrl+G"))
                {
                    if (!m_Scene.IsSelected(childIndex))
                    {
                        m_Scene.SelectEntity(childIndex, false);
                    }
                    CSceneEntityCommands::GroupSelection(*this);
                }

                if (!multiSelected && ImGui::MenuItem(lang.Word("save_prefab")))
                {
                    const std::filesystem::path targetDir = !m_CurrentAssetPath.empty()
                        ? m_CurrentAssetPath
                        : (std::filesystem::path(m_ProjectPath) / "resources");
                    std::filesystem::path savedPath;
                    if (CEntityFactory::SavePrefab(m_Scene, childIndex, targetDir, &savedPath))
                    {
                        m_Ui.m_AssetBrowser.m_AssetListCacheDirty = true;
                        m_Assets.RequestRefresh(m_ProjectPath);
                        const std::string status = "Saved prefab: " + savedPath.filename().string();
                        SetStatusMessage(status.c_str());
                    }
                }

                ImGui::Separator();
                HierarchyDrawCreateMenu(childIndex);

                ImGui::EndPopup();
            }

            ImGui::PushID(childIndex);
            if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
            {
                HierarchyHandleItemClick(childIndex);
            }
            ImGui::PopID();

            if (open)
            {
                HierarchyDrawEntityTree(childIndex);
                ImGui::TreePop();
            }
        }
        else
        {
            const float rowHeight = ImGui::GetTextLineHeight();
            const ImGuiPayload* pDragPayload = ImGui::GetDragDropPayload();
            const bool isDragSource = pDragPayload != nullptr && pDragPayload->IsDataType("ENTITY_INDEX") &&
                pDragPayload->DataSize == sizeof(int) && *static_cast<const int*>(pDragPayload->Data) == childIndex;
            if (isDragSource ||
                ImGui::IsRectVisible(ImVec2(std::max(1.0f, ImGui::GetContentRegionAvail().x), rowHeight)))
            {
                HierarchyDrawEntityItem(childIndex, !directMatch);
            }
            else
            {
                ImGui::Dummy(ImVec2(1.0f, rowHeight));
            }
            if (!HierarchyChildren(childIndex).empty())
            {
                ImGui::Indent();
                HierarchyDrawEntityTree(childIndex);
                ImGui::Unindent();
            }
        }
    }
}

void CEditor::DrawInspectorPanel(Shader shader, SPluginContext* pPluginCtx)
{
    SInspectorUiState& inspector = m_Ui.m_Inspector;

    ImGui::Begin(lang.Word("inspector"), &m_Preferences.m_ShowInspector);
    m_pPluginManager->DrawUiRegion(UI_INSPECTOR, *pPluginCtx);
    if (m_Ui.m_AnimatorWindow.DrawInspector(*this))
    {
        ImGui::End();
        return;
    }

    CEntity* pEntity = m_Scene.GetSelected();
    if (pEntity)
    {
        if (m_Scene.m_vSelectedEntities.size() > 1)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.45f, 0.78f, 1.0f, 1.0f));
            ImGui::Text("%d %s", static_cast<int>(m_Scene.m_vSelectedEntities.size()), lang.Word("objects_selected"));
            ImGui::PopStyleColor();
            ImGui::TextDisabled("%s", lang.Word("multi_edit_hint"));

            if (ImGui::SmallButton(lang.Word("group_selected")))
            {
                CSceneEntityCommands::GroupSelection(*this);
                pEntity = m_Scene.GetSelected();
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(lang.Word("enable_all")))
            {
                SaveState();
                for (int selIdx : m_Scene.m_vSelectedEntities)
                {
                    if (selIdx >= 0 && selIdx < static_cast<int>(m_Scene.m_vEntities.size()))
                    {
                        if (CMeshComponent* pMesh = m_Scene.m_vEntities[selIdx].GetMeshComponent())
                        {
                            pMesh->m_Enabled = true;
                        }
                    }
                }
                m_SceneDirty = true;
                RequestSceneRedraw();
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(lang.Word("disable_all")))
            {
                SaveState();
                for (int selIdx : m_Scene.m_vSelectedEntities)
                {
                    if (selIdx >= 0 && selIdx < static_cast<int>(m_Scene.m_vEntities.size()))
                    {
                        if (CMeshComponent* pMesh = m_Scene.m_vEntities[selIdx].GetMeshComponent())
                        {
                            pMesh->m_Enabled = false;
                        }
                    }
                }
                m_SceneDirty = true;
                RequestSceneRedraw();
            }

            static char s_aBatchTagBuf[64] = {};
            ImGui::SetNextItemWidth(130.0f);
            ImGui::InputTextWithHint("##batch_tag", lang.Word("add_tag"), s_aBatchTagBuf, sizeof(s_aBatchTagBuf));
            ImGui::SameLine();
            if (ImGui::SmallButton(lang.Word("apply")) && s_aBatchTagBuf[0] != '\0')
            {
                SaveState();
                const std::string tagStr(s_aBatchTagBuf);
                for (int selIdx : m_Scene.m_vSelectedEntities)
                {
                    if (selIdx >= 0 && selIdx < static_cast<int>(m_Scene.m_vEntities.size()))
                    {
                        auto& vTags = m_Scene.m_vEntities[selIdx].m_vTags;
                        if (std::find(vTags.begin(), vTags.end(), tagStr) == vTags.end())
                        {
                            vTags.push_back(tagStr);
                        }
                    }
                }
                s_aBatchTagBuf[0] = '\0';
                m_SceneDirty = true;
            }
            ImGui::Separator();
            ImGui::Spacing();
        }

        int prefabRootIndex = -1;
        int cursorIndex = m_Scene.m_Selected;
        int searchDepth = 0;
        while (cursorIndex >= 0 && cursorIndex < static_cast<int>(m_Scene.m_vEntities.size()) && searchDepth++ < 64)
        {
            if (!m_Scene.m_vEntities[cursorIndex].m_PrefabPath.empty())
            {
                prefabRootIndex = cursorIndex;
                break;
            }
            cursorIndex = m_Scene.m_vEntities[cursorIndex].m_ParentId;
        }

        if (prefabRootIndex >= 0 && CPrefabStage::IsActive(*this) &&
            m_Scene.m_vEntities[prefabRootIndex].m_ParentId < 0)
        {
            prefabRootIndex = -1;
        }
        if (prefabRootIndex >= 0)
        {
            CEntity& prefabRoot = m_Scene.m_vEntities[prefabRootIndex];
            const std::filesystem::path prefabFilePath(prefabRoot.m_PrefabPath);
            ImGui::TextColored(ImVec4(0.45f, 0.78f, 1.0f, 1.0f), lang.Word("prefab_n"),
                               prefabFilePath.filename().string().c_str());
            if (ImGui::Button(lang.Word("open")))
            {
                CPrefabStage::Open(*this, prefabFilePath);
                ImGui::End();
                return;
            }
            ImGui::SameLine();
            if (ImGui::Button(lang.Word("apply")))
            {
                if (CEntityFactory::SavePrefabToFile(m_Scene, prefabRootIndex, prefabFilePath))
                {
                    SaveState();
                    const int synced = CEntityFactory::SyncPrefabInstances(m_Scene, m_Assets, prefabFilePath,
                                                                           m_ComponentFactories, prefabRootIndex);
                    m_SceneDirty = true;
                    RequestSceneRedraw();
                    SetStatusMessage(TextFormat("Applied to prefab %s (synced %d instance(s))",
                                                prefabFilePath.filename().string().c_str(), synced));
                }
            }
            ImGui::SameLine();
            if (ImGui::Button(lang.Word("revert")))
            {
                SaveState();
                if (CEntityFactory::RevertPrefabInstance(m_Scene, m_Assets, prefabRootIndex, m_ComponentFactories))
                {
                    pEntity = m_Scene.GetSelected();
                    m_SceneDirty = true;
                    RequestSceneRedraw();
                    SetStatusMessage(
                        TextFormat("Reverted prefab instance: %s", prefabFilePath.filename().string().c_str()));
                }
            }
            ImGui::SameLine();
            if (ImGui::Button(lang.Word("unpack")))
            {
                SaveState();
                prefabRoot.m_PrefabPath.clear();
                m_SceneDirty = true;
                RequestSceneRedraw();
                SetStatusMessage("Unpacked prefab instance");
            }
            ImGui::Separator();
            ImGui::Spacing();
        }

        BeginSelectionUndoScope();
        char aInspectorName[128] = {};
        const size_t copied = pEntity->m_Name.copy(aInspectorName, sizeof(aInspectorName) - 1);
        aInspectorName[copied] = '\0';

        SEntityRenameState& rename = m_Ui.m_EntityRename;
        if (ImGui::InputText(lang.Word("name"), aInspectorName, IM_ARRAYSIZE(aInspectorName)))
        {
            if (rename.m_LastName != aInspectorName)
            {
                if (!rename.m_StateSaved || rename.m_EntityId != pEntity->m_Id)
                {
                    SaveState();
                    rename.m_StateSaved = true;
                    rename.m_EntityId = pEntity->m_Id;
                }
                CEntityFactory::AssignName(*pEntity, aInspectorName);
                rename.m_LastName = aInspectorName;
            }
        }
        else
        {
            rename.m_LastName = aInspectorName;
        }
        if (!ImGui::IsItemActive())
        {
            rename.m_StateSaved = false;
            rename.m_EntityId = -1;
        }

        ImGui::Spacing();
        const char* pCurrentTag = pEntity->m_vTags.empty() ? lang.Word("untagged") : pEntity->m_vTags.front().c_str();
        bool openAddTagPopup = false;
        if (ImGui::BeginCombo(lang.Word("tag"), pCurrentTag))
        {
            if (ImGui::Selectable(lang.Word("untagged"), pEntity->m_vTags.empty()))
            {
                if (!pEntity->m_vTags.empty())
                {
                    SaveState();
                    pEntity->m_vTags.clear();
                }
            }

            for (size_t tagIndex = 0; tagIndex < pEntity->m_vTags.size(); ++tagIndex)
            {
                ImGui::PushID(static_cast<int>(tagIndex));
                ImGui::Selectable(pEntity->m_vTags[tagIndex].c_str(), tagIndex == 0);
                ImGui::SameLine();
                if (ImGui::SmallButton("x"))
                {
                    SaveState();
                    pEntity->m_vTags.erase(pEntity->m_vTags.begin() + static_cast<std::ptrdiff_t>(tagIndex));
                    ImGui::PopID();
                    break;
                }
                ImGui::PopID();
            }

            ImGui::Separator();
            if (ImGui::Selectable(lang.Word("add_tag_2")))
            {
                openAddTagPopup = true;
            }
            ImGui::EndCombo();
        }

        if (openAddTagPopup)
        {
            ImGui::OpenPopup("AddTagPopup");
        }
        if (ImGui::BeginPopup("AddTagPopup"))
        {
            ImGui::TextUnformatted(lang.Word("add_tag"));
            ImGui::InputText("##tag_name", inspector.m_aTagBuffer, IM_ARRAYSIZE(inspector.m_aTagBuffer));
            if (ImGui::Button(lang.Word("add")) && inspector.m_aTagBuffer[0] != '\0')
            {
                const std::string newTag(inspector.m_aTagBuffer);
                if (std::find(pEntity->m_vTags.begin(), pEntity->m_vTags.end(), newTag) == pEntity->m_vTags.end())
                {
                    SaveState();
                    pEntity->m_vTags.push_back(newTag);
                }
                inspector.m_aTagBuffer[0] = '\0';
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button(lang.Word("cancel")))
            {
                inspector.m_aTagBuffer[0] = '\0';
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        const quark::physics::SPhysicsLayerSettings& layers = quark::script::CScriptEngine::Get().GetPhysicsLayers();
        const std::string currentLayerName = layers.LayerToName(pEntity->m_Layer);
        const std::string currentLayerLabel =
            std::to_string(pEntity->m_Layer) + ": " + (currentLayerName.empty() ? "-" : currentLayerName);
        bool openLayerSettings = false;
        bool openChangeLayerPopup = false;
        const int inspectedIndex = static_cast<int>(pEntity - m_Scene.m_vEntities.data());
        if (ImGui::BeginCombo(lang.Word("layer"), currentLayerLabel.c_str()))
        {
            for (int layer = 0; layer < quark::physics::LAYER_COUNT; ++layer)
            {
                const std::string layerName = layers.LayerToName(layer);
                if (layerName.empty() && layer != pEntity->m_Layer)
                {
                    continue;
                }
                const std::string layerLabel = std::to_string(layer) + ": " + (layerName.empty() ? "-" : layerName);
                if (ImGui::Selectable(layerLabel.c_str(), layer == pEntity->m_Layer))
                {
                    const std::vector<int> vTargets = CollectLayerTargets(m_Scene, inspectedIndex);
                    if (LayerTargetsHaveChildren(m_Scene, vTargets))
                    {
                        inspector.m_PendingLayer = layer;
                        openChangeLayerPopup = true;
                    }
                    else
                    {
                        SaveState();
                        ApplyEntityLayer(m_Scene, vTargets, layer, false);
                    }
                }
            }
            ImGui::Separator();
            if (ImGui::Selectable(lang.Word("add_layer")))
            {
                openLayerSettings = true;
            }
            ImGui::EndCombo();
        }
        if (openLayerSettings)
        {
            m_ProjectSettingsError.clear();
            if (!CProjectService::LoadBuildSettings(m_ProjectPath, m_BuildSettings))
            {
                m_ProjectSettingsError = lang.Word("project_settings_load_error");
            }
            m_ProjectSettingsTab = 2;
            m_ShowProjectSettings = true;
        }
        const std::string changeLayerTitle = std::string(lang.Word("change_layer")) + "###ChangeLayerPopup";
        if (openChangeLayerPopup)
        {
            ImGui::OpenPopup(changeLayerTitle.c_str());
        }
        if (ImGui::BeginPopupModal(changeLayerTitle.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            const int pendingLayer = inspector.m_PendingLayer;
            const std::string pendingName = layers.LayerToName(pendingLayer);
            ImGui::Text(lang.Word("change_layer_children"), pendingName.empty() ? "-" : pendingName.c_str());
            ImGui::Spacing();
            int choice = 0;
            if (ImGui::Button(lang.Word("yes_change_children")))
            {
                choice = 1;
            }
            ImGui::SameLine();
            if (ImGui::Button(lang.Word("no_this_object_only")))
            {
                choice = 2;
            }
            ImGui::SameLine();
            if (ImGui::Button(lang.Word("cancel")))
            {
                choice = 3;
            }
            if (choice != 0)
            {
                if (choice != 3 && quark::physics::SPhysicsLayerSettings::IsValidLayer(pendingLayer))
                {
                    SaveState();
                    ApplyEntityLayer(m_Scene, CollectLayerTargets(m_Scene, inspectedIndex), pendingLayer, choice == 1);
                }
                inspector.m_PendingLayer = -1;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        ImGui::Spacing();
        const SMultiEditSnapshot multiEditBefore = CMultiEdit::Capture(*this);
        CComponentUIHelper::DrawEntityInspector(*this, *pEntity, shader);
        CMultiEdit::Propagate(*this, multiEditBefore, shader);
        EndUndoScope();

        if (m_Ui.m_Layout.m_SceneAssetDragging)
        {
            const std::filesystem::path draggedPath = !m_Ui.m_Layout.m_DraggedSceneAssetPath.empty()
                ? std::filesystem::path(m_Ui.m_Layout.m_DraggedSceneAssetPath)
                : std::filesystem::path(m_Ui.m_Layout.m_DraggedSceneAssetName);
            const bool canApply = CSceneAssetDrop::IsMaterialExtension(draggedPath) ||
                CSceneAssetDrop::IsTextureExtension(draggedPath) || CSceneAssetDrop::IsScriptExtension(draggedPath) ||
                CSceneAssetDrop::IsModelPath(*this, m_Ui.m_Layout.m_DraggedSceneAssetName, draggedPath);

            if (canApply && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
            {
                const ImVec2 winMin = ImGui::GetWindowPos();
                const ImVec2 winSize = ImGui::GetWindowSize();
                ImGui::GetWindowDrawList()->AddRect(winMin, ImVec2(winMin.x + winSize.x, winMin.y + winSize.y),
                                                    IM_COL32(80, 180, 255, 220), 4.0f, 2.5f);

                if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
                {
                    if (CSceneAssetDrop::ApplyAssetToEntity(*this, *pEntity, m_Ui.m_Layout.m_DraggedSceneAssetName,
                                                            m_Ui.m_Layout.m_DraggedSceneAssetPath))
                    {
                        const std::string msg =
                            std::string(lang.Word("applied_asset")) + ": " + draggedPath.filename().string();
                        SetStatusMessage(msg.c_str());
                    }
                    m_Ui.m_Layout.m_SceneAssetDragging = false;
                    m_Ui.m_Layout.m_DraggedSceneAssetName.clear();
                    m_Ui.m_Layout.m_DraggedSceneAssetPath.clear();
                }
            }
        }
    }
    else if (!m_Ui.m_AnimationWindow.DrawAssetInspector(*this))
    {
        DrawSelectedTextureInspector(*this);
    }

    ImGui::End();
}

void CEditor::DrawScenePanel(CFlyCamera& camera, SPluginContext* pPluginCtx)
{
    CViewportState& viewport = m_Ui.m_Viewport;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const ImGuiWindowFlags sceneWindowFlags =
        (viewport.m_Hovered || camera.m_Active) ? ImGuiWindowFlags_NoMove : ImGuiWindowFlags_None;
    if (ImGui::Begin(lang.Word("scene"), &m_Preferences.m_ShowScene, sceneWindowFlags))
    {
        viewport.m_Visible = true;
        m_pPluginManager->DrawUiRegion(UI_SCENE, *pPluginCtx);
        CSceneToolbar::Draw(*this, camera);

        DrawSceneViewport(viewport, camera, true);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void CEditor::SetScene2DMode(CFlyCamera& camera, bool enabled)
{
    if (m_Scene2DMode == enabled)
    {
        return;
    }

    camera.ReleaseCapture();
    if (enabled)
    {
        m_CameraBefore2D = camera.m_Cam;
        m_CameraPitchBefore2D = camera.m_Pitch;
        m_CameraYawBefore2D = camera.m_Yaw;
    }
    else
    {
        camera.m_Cam = m_CameraBefore2D;
        camera.m_Pitch = m_CameraPitchBefore2D;
        camera.m_Yaw = m_CameraYawBefore2D;
    }
    m_Scene2DMode = enabled;
}

void CEditor::DrawGamePanel(CFlyCamera& camera)
{
    if (m_SelectGameTab)
    {
        ImGui::SetNextWindowFocus();
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const ImGuiWindowFlags gameWindowFlags =
        m_Ui.m_GameViewport.m_Hovered ? ImGuiWindowFlags_NoMove : ImGuiWindowFlags_None;
    const bool isOpen = ImGui::Begin(lang.Word("game"), &m_ShowGameView, gameWindowFlags);
    m_SelectGameTab = false;
    if (isOpen)
    {
        m_Ui.m_GameViewport.m_Visible = true;
        m_GameViewActive = m_IsPlaying || ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        if (!m_IsPlaying && m_GameViewActive)
        {
            camera.ReleaseCapture();
        }
        ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + 6.0f, ImGui::GetCursorPosY() + 3.0f));
        ImGui::SetNextItemWidth(190.0f);
        const int aspectIndex =
            std::clamp(m_Preferences.m_GameViewAspect, 0, static_cast<int>(GAME_VIEW_ASPECTS.size()) - 1);
        const std::string currentAspectLabel = GameViewAspectLabel(ResolveGameViewAspect(aspectIndex, m_BuildSettings));
        if (ImGui::BeginCombo("##game_view_aspect", currentAspectLabel.c_str(), ImGuiComboFlags_HeightLargest))
        {
            for (int i = 0; i < static_cast<int>(GAME_VIEW_ASPECTS.size()); ++i)
            {
                if (i == static_cast<int>(GAME_VIEW_ASPECTS.size()) - 3)
                {
                    ImGui::Separator();
                }
                const std::string aspectLabel = GameViewAspectLabel(ResolveGameViewAspect(i, m_BuildSettings));
                if (ImGui::Selectable(aspectLabel.c_str(), i == aspectIndex) && i != aspectIndex)
                {
                    m_Preferences.m_GameViewAspect = i;
                    m_Preferences.Save();
                }
            }
            ImGui::EndCombo();
        }
        DrawSceneViewport(m_Ui.m_GameViewport, camera, false);
    }
    else
    {
        m_GameViewActive = false;
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void CEditor::DrawSceneViewport(CViewportState& viewport, CFlyCamera& camera, bool sceneView)
{
    viewport.m_WindowPos = ImGui::GetCursorScreenPos();
    viewport.m_WindowSize = ImGui::GetContentRegionAvail();
    if (!sceneView)
    {
        const ImVec2 available = viewport.m_WindowSize;
        const SGameViewAspect aspect = ResolveGameViewAspect(m_Preferences.m_GameViewAspect, m_BuildSettings);
        const bool fixedResolution =
            aspect.m_Kind == EGameViewSize::RESOLUTION || aspect.m_Kind == EGameViewSize::BUILD_WINDOW;
        viewport.m_RenderSize = fixedResolution ? ImVec2(aspect.m_Width, aspect.m_Height) : ImVec2(0.0f, 0.0f);
        const ImVec2 fitted = FitAspect(available, aspect);
        if (fitted.x < available.x || fitted.y < available.y)
        {
            ImGui::GetWindowDrawList()->AddRectFilled(
                viewport.m_WindowPos,
                ImVec2(viewport.m_WindowPos.x + available.x, viewport.m_WindowPos.y + available.y),
                IM_COL32(16, 17, 20, 255));
            viewport.m_WindowPos.x += std::floor((available.x - fitted.x) * 0.5f);
            viewport.m_WindowPos.y += std::floor((available.y - fitted.y) * 0.5f);
            viewport.m_WindowSize = fitted;
        }
    }

    if (viewport.m_WindowSize.x > 0 && viewport.m_WindowSize.y > 0)
    {
        const ImVec2 renderSize = viewport.GetRenderSize();
        if (viewport.m_RenderTexture.id == 0 ||
            viewport.m_RenderTexture.texture.width != static_cast<int>(renderSize.x) ||
            viewport.m_RenderTexture.texture.height != static_cast<int>(renderSize.y))
        {
            viewport.Release();
            viewport.m_RenderTexture =
                LoadRenderTexture(static_cast<int>(renderSize.x), static_cast<int>(renderSize.y));
        }

        if (viewport.m_RenderTexture.id > 0)
        {
            const RendererType backend = GetCurrentBackend();
            const bool topLeftTextureBackend =
                backend == RendererType::D3D11 || backend == RendererType::D3D12 || backend == RendererType::Vulkan;
            QcImGuiAddImage(ImGui::GetWindowDrawList(), &viewport.m_RenderTexture.texture, viewport.m_WindowPos,
                            ImVec2(viewport.m_WindowPos.x + viewport.m_WindowSize.x,
                                   viewport.m_WindowPos.y + viewport.m_WindowSize.y),
                            topLeftTextureBackend ? ImVec2(0, 0) : ImVec2(0, 1),
                            topLeftTextureBackend ? ImVec2(1, 1) : ImVec2(1, 0));
        }

        if (!sceneView && !m_GameCameraAvailable && !quark::gui::SceneHasActiveUiWidgets(m_Scene))
        {
            const float textFontSize = ImGui::GetFontSize() * 2.5f;
            const char* pCameraMessage = lang.Word("no_cameras_found");
            const char* pFaceMessage = ":(";
            const ImVec2 cameraMessageSize =
                ImGui::GetFont()->CalcTextSizeA(textFontSize, FLT_MAX, 0.0f, pCameraMessage);
            const ImVec2 faceMessageSize = ImGui::GetFont()->CalcTextSizeA(textFontSize, FLT_MAX, 0.0f, pFaceMessage);
            const float textHeight = cameraMessageSize.y + faceMessageSize.y;
            const ImVec2 cameraMessagePosition(viewport.m_WindowPos.x +
                                                   (viewport.m_WindowSize.x - cameraMessageSize.x) * 0.5f,
                                               viewport.m_WindowPos.y + (viewport.m_WindowSize.y - textHeight) * 0.5f);
            const ImVec2 faceMessagePosition(viewport.m_WindowPos.x +
                                                 (viewport.m_WindowSize.x - faceMessageSize.x) * 0.5f,
                                             cameraMessagePosition.y + cameraMessageSize.y);
            ImDrawList* pDrawList = ImGui::GetWindowDrawList();
            pDrawList->AddRectFilled(viewport.m_WindowPos,
                                     ImVec2(viewport.m_WindowPos.x + viewport.m_WindowSize.x,
                                            viewport.m_WindowPos.y + viewport.m_WindowSize.y),
                                     IM_COL32(0, 0, 0, 255));
            pDrawList->AddText(ImGui::GetFont(), textFontSize, cameraMessagePosition, IM_COL32(230, 230, 230, 255),
                               pCameraMessage);
            pDrawList->AddText(ImGui::GetFont(), textFontSize, faceMessagePosition, IM_COL32(230, 230, 230, 255),
                               pFaceMessage);
        }

        const ImVec2 mousePos = ImGui::GetIO().MousePos;
        const bool mouseInsideViewportRect = mousePos.x >= viewport.m_WindowPos.x &&
            mousePos.x <= viewport.m_WindowPos.x + viewport.m_WindowSize.x && mousePos.y >= viewport.m_WindowPos.y &&
            mousePos.y <= viewport.m_WindowPos.y + viewport.m_WindowSize.y;
        const bool anyPopupOpen =
            ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        viewport.m_Hovered =
            mouseInsideViewportRect && ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() && !anyPopupOpen;
        viewport.m_Focused = ImGui::IsWindowFocused();

        if (sceneView)
        {
            CGizmoController::Draw(*this, camera);
            DrawRigidbodyBadge(m_Scene.GetSelected(), viewport);
            const CViewportState& preview = m_Ui.m_CameraPreview;
            const CEntity* pPreviewEntity = m_Scene.GetSelected();
            if (!m_IsPlaying && preview.m_Visible && preview.m_RenderTexture.id > 0 && pPreviewEntity)
            {
                const RendererType backend = GetCurrentBackend();
                const bool topLeftTextureBackend =
                    backend == RendererType::D3D11 || backend == RendererType::D3D12 || backend == RendererType::Vulkan;
                const float titleHeight = ImGui::GetTextLineHeight() + 6.0f;
                const ImVec2 imageMax(viewport.m_WindowPos.x + viewport.m_WindowSize.x - 10.0f,
                                      viewport.m_WindowPos.y + viewport.m_WindowSize.y - 10.0f);
                const ImVec2 imageMin(imageMax.x - preview.m_WindowSize.x, imageMax.y - preview.m_WindowSize.y);
                const ImVec2 frameMin(imageMin.x - 1.0f, imageMin.y - titleHeight);
                const ImVec2 frameMax(imageMax.x + 1.0f, imageMax.y + 1.0f);
                ImDrawList* pDraw = ImGui::GetWindowDrawList();
                pDraw->AddRectFilled(frameMin, frameMax, IM_COL32(18, 20, 26, 235), 4.0f);
                pDraw->AddText(ImVec2(imageMin.x + 6.0f, frameMin.y + 3.0f), IM_COL32(220, 224, 232, 255),
                               pPreviewEntity->m_Name.c_str());
                QcImGuiAddImage(pDraw, &preview.m_RenderTexture.texture, imageMin, imageMax,
                                topLeftTextureBackend ? ImVec2(0, 0) : ImVec2(0, 1),
                                topLeftTextureBackend ? ImVec2(1, 1) : ImVec2(1, 0));
                pDraw->AddRect(frameMin, frameMax, IM_COL32(70, 76, 90, 255), 4.0f);
            }
            m_Ui.m_ParticlePreview.DrawOverlay(*this, viewport);
            if (!m_IsPlaying)
            {
                CPolygonEditor::Draw(*this, camera.GetCamera());
                CSceneAssetDrop::Handle(*this, camera.GetCamera());
            }
        }
    }
}

void CEditor::BeginEntityRename(int entityIndex)
{
    if (entityIndex < 0 || entityIndex >= static_cast<int>(m_Scene.m_vEntities.size()))
    {
        return;
    }
    SMeshEditState& edit = m_Ui.m_MeshEdit;
    edit.m_RenamingIndex = entityIndex;
    edit.m_RenameFocusPending = true;
    edit.m_RenameActivated = false;
    edit.m_RenameWaitFrames = 0;
    const size_t copied = m_Scene.m_vEntities[static_cast<size_t>(entityIndex)].m_Name.copy(
        edit.m_aRenameBuffer, sizeof(edit.m_aRenameBuffer) - 1);
    edit.m_aRenameBuffer[copied] = '\0';
}

void CEditor::HierarchyDrawRenameField(int entityIndex)
{
    SMeshEditState& edit = m_Ui.m_MeshEdit;
    const bool focusPending = edit.m_RenameFocusPending;
    if (focusPending)
    {
        ImGui::SetKeyboardFocusHere();
        ImGui::SetScrollHereY(0.5f);
        edit.m_RenameFocusPending = false;
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool submitted = ImGui::InputText("##HierarchyRename", edit.m_aRenameBuffer, sizeof(edit.m_aRenameBuffer),
                                            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    if (ImGui::IsItemActive())
    {
        edit.m_RenameActivated = true;
    }
    if (focusPending)
    {
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        edit.m_RenamingIndex = -1;
        return;
    }
    if (!edit.m_RenameActivated)
    {
        if (++edit.m_RenameWaitFrames > 5)
        {
            edit.m_RenamingIndex = -1;
        }
        return;
    }
    if (submitted || !ImGui::IsItemActive())
    {
        CEntity& entity = m_Scene.m_vEntities[static_cast<size_t>(entityIndex)];
        if (edit.m_aRenameBuffer[0] != '\0' && entity.m_Name != edit.m_aRenameBuffer)
        {
            SaveStateFor({ entityIndex });
            CEntityFactory::AssignName(entity, edit.m_aRenameBuffer);
            m_SceneDirty = true;
        }
        edit.m_RenamingIndex = -1;
    }
}

void CEditor::DrawAboutModal()
{
    if (m_Ui.m_Layout.m_ShowAboutWindow)
    {
        ImGui::OpenPopup(lang.Word("about_quark_engine"));
        m_Ui.m_Layout.m_ShowAboutWindow = false;
    }

    if (ImGui::BeginPopupModal(lang.Word("about_quark_engine"), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        constexpr float LOGO_WIDTH = 400.0f;
        constexpr float LOGO_HEIGHT = LOGO_WIDTH * 648.0f / 1500.0f;

        const Texture2D* pLogo = m_Textures.Load("assets/img/quark_engine.png");
        if (pLogo != nullptr)
        {
            const float logoOffsetX = (ImGui::GetContentRegionAvail().x - LOGO_WIDTH) * 0.5f;
            if (logoOffsetX > 0.0f)
            {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + logoOffsetX);
            }
            QcImGuiImage(pLogo, ImVec2(LOGO_WIDTH, LOGO_HEIGHT));
            ImGui::Spacing();
        }

        const auto backend = GetCurrentBackend();

#if defined(__MINGW32__) || defined(__MINGW64__)
        constexpr const char* compilerName = "MinGW";
#elif defined(__clang__)
        constexpr const char* compilerName = "Clang";
#elif defined(_MSC_VER)
        constexpr const char* compilerName = "MSVC";
#elif defined(__GNUC__)
        constexpr const char* compilerName = "GCC";
#else
        constexpr const char* compilerName = "Unknown";
#endif

        ImGui::Text(lang.Word("quark_engine_n_build_n_n_using_n_and_n"), QUARK_ENGINE_VERSION,
                    QUARK_ENGINE_BUILD_NUMBER, QUARK_ENGINE_BUILD_DATE_STRING,
                    backend == RendererType::OpenGL       ? "OpenGL"
                        : backend == RendererType::Vulkan ? "Vulkan"
                        : backend == RendererType::D3D11  ? "Direct3D 11"
                        : backend == RendererType::D3D12  ? "Direct3D 12"
                        : backend == RendererType::Auto   ? "Auto"
                                                          : "Unknown",
                    compilerName);

        ImGui::Text("Copyright (c) 2026 valme Pty Ltd");
        ImGui::Separator();
        ImGui::Text(lang.Word("quarkcore_version"), QC_VERSION_STRING, "stable");
        ImGui::Text(lang.Word("imgui_version"), IMGUI_VERSION);
        ImGui::Spacing();

        ImGui::TextColored(ImVec4(0.2f, 0.6f, 1.0f, 1.0f), "%s", lang.Word("website"));
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", lang.Word("open_website"));
            if (ImGui::IsMouseClicked(0))
            {
                CDesktopIntegration::OpenUrl("https://quark-engine.github.io/");
            }
        }

        ImGui::TextColored(ImVec4(0.2f, 0.6f, 1.0f, 1.0f), "%s", lang.Word("discord_server"));
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", lang.Word("join_discord_server"));
            if (ImGui::IsMouseClicked(0))
            {
                CDesktopIntegration::OpenUrl("https://discord.gg/ttzpFBhy9Y");
            }
        }

        ImGui::TextColored(ImVec4(0.2f, 0.6f, 1.0f, 1.0f), "%s", lang.Word("api_docs"));
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", lang.Word("open_docs"));
            if (ImGui::IsMouseClicked(0))
            {
                CDesktopIntegration::OpenUrl("https://quark-engine.gitbook.io/quark-engine-docs");
            }
        }

        ImGui::Spacing();
        if (ImGui::Button(lang.Word("close"), ImVec2(120, 0)))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void CEditor::DrawPreferencesUi(CFlyCamera& camera, SPluginContext* pPluginCtx)
{
    if (!m_Ui.m_Modal.m_ShowPreferences)
    {
        return;
    }

    ImGui::Begin(lang.Word("preferences"), &m_Ui.m_Modal.m_ShowPreferences);
    if (camera.m_Active &&
        (ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByPopup |
                                ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) ||
         ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)))
    {
        camera.ReleaseCapture();
    }
    ImGui::Text("%s", lang.Word("preferences"));
    ImGui::Separator();

    bool preferencesChanged = false;
    if (ImGui::BeginTabBar("PreferencesTabs"))
    {
        if (ImGui::BeginTabItem(lang.Word("general")))
        {
            preferencesChanged |= DrawPreferencesGeneralTab();
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem(lang.Word("rendering")))
        {
            preferencesChanged |= DrawPreferencesRenderingTab(camera);
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem(lang.Word("interface")))
        {
            preferencesChanged |= DrawPreferencesInterfaceTab();
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem(lang.Word("plugins")))
        {
            preferencesChanged |= DrawPreferencesPluginsTab(pPluginCtx);
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    if (preferencesChanged)
    {
        m_Preferences.Save();
    }

    ImGui::End();
}

bool CEditor::DrawPreferencesGeneralTab()
{
    SPreferencesUiState& prefs = m_Ui.m_Preferences;

    if (prefs.m_LanguageIndex == -1)
    {
        prefs.m_LanguageIndex = CLanguageCatalog::IndexOf(CLanguageManager::Get().m_Current.c_str());
    }

    bool changed = false;

    ImGui::Text("%s", lang.Word("language"));
    if (ImGui::Combo("##language_combo", &prefs.m_LanguageIndex, CLanguageCatalog::GetLabel, nullptr,
                     CLanguageCatalog::Count()))
    {
        ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
        lang.SetLang(CLanguageCatalog::Code(prefs.m_LanguageIndex));
        ImGui::LoadIniSettingsFromDisk(ImGui::GetIO().IniFilename);
        changed = true;
    }

    changed |= ImGui::Checkbox(lang.Word("wireframe"), &m_Preferences.m_WireframeEnabled);
    changed |= ImGui::Checkbox(lang.Word("show_collision_shapes"), &m_Preferences.m_ShowColliders);
    changed |= ImGui::Checkbox(lang.Word("confirm_delete"), &m_Preferences.m_ConfirmDelete);
    changed |= ImGui::Checkbox(lang.Word("show_bounding_boxes"), &m_Preferences.m_ShowBoundingBoxes);
    changed |= ImGui::Checkbox(lang.Word("focus_camera_on_selection"), &m_Preferences.m_FocusOnSelection);
    changed |= ImGui::Checkbox(lang.Word("confirm_exit_unsaved"), &m_Preferences.m_ConfirmExit);
    changed |= ImGui::Checkbox(lang.Word("open_last_project"), &m_Preferences.m_OpenLastProject);
    if (ImGui::Checkbox(lang.Word("check_for_updates"), &m_Preferences.m_CheckForUpdates))
    {
        changed = true;
        if (m_pUpdateNotice)
        {
            m_pUpdateNotice->Start(m_Preferences);
        }
    }

    return changed;
}

bool CEditor::DrawPreferencesPluginsTab(SPluginContext* pPluginCtx)
{
    bool changed = false;

    ImGui::TextUnformatted(lang.Word("loaded_plugins"));

    if (!m_pPluginManager)
    {
        ImGui::TextUnformatted(lang.Word("plugin_manager_unavailable"));
        return false;
    }

    const std::vector<SLoadedPlugin>& vPlugins = m_pPluginManager->GetPlugins();
    const auto normalizePluginPath = [](const std::string& path)
    {
        return std::filesystem::path(path).lexically_normal().string();
    };

    const auto findDisabledPlugin = [&normalizePluginPath, this](const std::string& pluginPath)
    {
        const std::string normalizedPath = normalizePluginPath(pluginPath);
        return std::find_if(m_Preferences.m_vDisabledPlugins.begin(), m_Preferences.m_vDisabledPlugins.end(),
                            [&normalizePluginPath, &normalizedPath](const std::string& disabledPath)
                            {
                                return normalizePluginPath(disabledPath) == normalizedPath;
                            });
    };

    const auto findLoadedPlugin = [&vPlugins, &normalizePluginPath](const std::string& pluginPath)
    {
        const auto iterator =
            std::find_if(vPlugins.begin(), vPlugins.end(),
                         [&normalizePluginPath, &pluginPath](const SLoadedPlugin& plugin)
                         {
                             return normalizePluginPath(plugin.m_FilePath) == normalizePluginPath(pluginPath);
                         });

        if (iterator == vPlugins.end())
        {
            return static_cast<const SLoadedPlugin*>(nullptr);
        }

        return &(*iterator);
    };

    std::vector<std::pair<std::string, bool>> vRows;
    const auto addPluginRow = [&vRows, &normalizePluginPath](const std::string& pluginPath, bool enabled)
    {
        const std::string normalizedPath = normalizePluginPath(pluginPath);
        const auto iterator =
            std::find_if(vRows.begin(), vRows.end(),
                         [&normalizePluginPath, &normalizedPath](const std::pair<std::string, bool>& row)
                         {
                             return normalizePluginPath(row.first) == normalizedPath;
                         });

        if (iterator != vRows.end())
        {
            iterator->second = enabled;
            return;
        }

        vRows.emplace_back(normalizedPath, enabled);
    };

    for (const SLoadedPlugin& plugin : vPlugins)
    {
        const std::string normalizedPath = normalizePluginPath(plugin.m_FilePath);
        addPluginRow(normalizedPath, findDisabledPlugin(normalizedPath) == m_Preferences.m_vDisabledPlugins.end());
    }

    for (const std::string& path : m_Preferences.m_vDisabledPlugins)
    {
        const std::string normalizedPath = normalizePluginPath(path);
        if (findLoadedPlugin(normalizedPath) == nullptr)
        {
            addPluginRow(normalizedPath, false);
        }
    }

    std::sort(vRows.begin(), vRows.end(),
              [](const std::pair<std::string, bool>& lhs, const std::pair<std::string, bool>& rhs)
              {
                  return lhs.first < rhs.first;
              });

    std::vector<std::pair<std::string, bool>> vPendingToggles;

    if (vRows.empty())
    {
        ImGui::TextDisabled("%s", lang.Word("no_plugins_loaded"));
    }
    else if (ImGui::BeginTable("PluginsTable", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg))
    {
        ImGui::TableSetupColumn(lang.Word("enabled"), ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn(lang.Word("plugin"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableHeadersRow();

        for (std::pair<std::string, bool>& row : vRows)
        {
            const std::string& pluginPath = row.first;
            const SLoadedPlugin* pLoadedPlugin = findLoadedPlugin(pluginPath);
            bool enabled = row.second;

            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(pluginPath.c_str());
            if (ImGui::Checkbox("", &enabled))
            {
                vPendingToggles.emplace_back(pluginPath, enabled);
                changed = true;
            }
            ImGui::PopID();

            ImGui::TableSetColumnIndex(1);
            ImGui::BeginGroup();
            if (pLoadedPlugin != nullptr && pLoadedPlugin->m_pPlugin != nullptr)
            {
                const char* pPluginName = pLoadedPlugin->m_pPlugin->m_pName;
                const char* pPluginVersion = pLoadedPlugin->m_pPlugin->m_pVersion;
                if (pPluginName != nullptr)
                {
                    ImGui::TextUnformatted(pPluginName);
                }
                else
                {
                    const std::string fileName = std::filesystem::path(pluginPath).filename().string();
                    ImGui::TextUnformatted(fileName.c_str());
                }
                if (pPluginVersion != nullptr && pPluginVersion[0] != '\0')
                {
                    ImGui::SameLine();
                    ImGui::TextDisabled("v%s", pPluginVersion);
                }
            }
            else
            {
                const std::string fileName = std::filesystem::path(pluginPath).filename().string();
                ImGui::TextUnformatted(fileName.c_str());
            }
            ImGui::TextDisabled("%s", pluginPath.c_str());
            ImGui::EndGroup();
        }

        ImGui::EndTable();
    }

    for (const std::pair<std::string, bool>& pendingToggle : vPendingToggles)
    {
        const std::string& pluginPath = pendingToggle.first;
        const bool enabled = pendingToggle.second;
        const auto loadedPluginIterator =
            std::find_if(vPlugins.begin(), vPlugins.end(),
                         [&normalizePluginPath, &pluginPath](const SLoadedPlugin& plugin)
                         {
                             return normalizePluginPath(plugin.m_FilePath) == normalizePluginPath(pluginPath);
                         });
        const bool isLoaded = loadedPluginIterator != vPlugins.end();

        if (enabled)
        {
            auto iterator = findDisabledPlugin(pluginPath);
            if (iterator != m_Preferences.m_vDisabledPlugins.end())
            {
                m_Preferences.m_vDisabledPlugins.erase(iterator);
            }

            if (!isLoaded)
            {
                m_pPluginManager->LoadOne(pluginPath, pPluginCtx);
            }
        }
        else
        {
            if (findDisabledPlugin(pluginPath) == m_Preferences.m_vDisabledPlugins.end())
            {
                m_Preferences.m_vDisabledPlugins.push_back(pluginPath);
            }

            if (isLoaded)
            {
                const int pluginIndex = static_cast<int>(std::distance(vPlugins.begin(), loadedPluginIterator));
                m_pPluginManager->UnloadPlugin(pluginIndex);
            }
        }
    }

    return changed;
}

bool CEditor::DrawPreferencesRenderingTab(CFlyCamera& camera)
{
    bool changed = false;
    changed |= ImGui::Checkbox(lang.Word("show_scene_grid"), &m_Preferences.m_ShowGrid);
    changed |= ImGui::Checkbox(lang.Word("show_coordinate_axes"), &m_Preferences.m_ShowAxes);
    changed |= ImGui::Checkbox(lang.Word("limit_frame_rate"), &m_Preferences.m_LimitFps);
    ImGui::BeginDisabled(!m_Preferences.m_LimitFps);
    bool matchMonitor = m_Preferences.m_TargetFps <= 0;
    if (ImGui::Checkbox(lang.Word("match_monitor_refresh_rate"), &matchMonitor))
    {
        m_Preferences.m_TargetFps = matchMonitor ? 0 : std::clamp(m_Preferences.ResolveTargetFps(), 30, 240);
        changed = true;
    }
    ImGui::BeginDisabled(matchMonitor);
    int targetFps = m_Preferences.ResolveTargetFps();
    if (ImGui::SliderInt(lang.Word("target_fps"), &targetFps, 30, 240) && !matchMonitor)
    {
        m_Preferences.m_TargetFps = targetFps;
        changed = true;
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    changed |= ImGui::SliderFloat(lang.Word("camera_speed"), &m_Preferences.m_CameraSpeed, 0.1f, 20.0f, "%.1f");
    changed |=
        ImGui::SliderFloat(lang.Word("camera_sensitivity"), &m_Preferences.m_CameraSensitivity, 0.0005f, 0.02f, "%.4f");
    changed |=
        ImGui::SliderFloat(lang.Word("zoom_sensitivity"), &m_Preferences.m_CameraZoomSensitivity, 0.1f, 5.0f, "%.1f");
    changed |= ImGui::Checkbox(lang.Word("orbit_camera_controls"), &m_Preferences.m_OrbitCamera);
    changed |= ImGui::SliderFloat(lang.Word("camera_fov"), &m_Preferences.m_CameraFov, 20.0f, 120.0f, "%.0f deg");
    changed |= ImGui::SliderFloat(lang.Word("shadow_bias"), &m_Preferences.m_ShadowBias, 0.0001f, 0.05f, "%.4f");

    const char* apShadowFilterNames[] = { lang.Word("bilinear_2x2"), lang.Word("poisson_8tap"),
                                          lang.Word("poisson_16tap") };
    changed |=
        ImGui::Combo(lang.Word("shadow_filtering"), &m_Preferences.m_ShadowFilterQuality, apShadowFilterNames, 3);
    changed |= ImGui::Checkbox(lang.Word("procedural_skybox"), &m_Preferences.m_SkyboxEnabled);
    changed |= ImGui::Checkbox(lang.Word("aces_tone_mapping"), &m_Preferences.m_ToneMappingEnabled);
    changed |= ImGui::SliderFloat(lang.Word("exposure"), &m_Preferences.m_Exposure, 0.2f, 3.0f, "%.2f");
    changed |= ImGui::SliderFloat(lang.Word("bloom_strength"), &m_Preferences.m_BloomStrength, 0.0f, 1.5f, "%.2f");
    changed |= ImGui::SliderInt(lang.Word("undo_history_limit"), &m_Preferences.m_UndoHistoryLimit, 10, 500);
    camera.m_Cam.fovy = m_Preferences.m_CameraFov;

    const char* apBackendNames[] = { lang.Word("auto"), "OpenGL", "Vulkan", "Direct3D 11", "Direct3D 12" };
    const int aBackendValues[] = { 0, 1, 2, 3, 4 };
    int backendIndex = 0;
    for (int i = 0; i < 5; ++i)
    {
        if (m_Preferences.m_RendererBackend == aBackendValues[i])
        {
            backendIndex = i;
            break;
        }
    }
    ImGui::TextUnformatted(lang.Word("renderer_backend_restart"));
    if (ImGui::Combo("##renderer_backend", &backendIndex, apBackendNames, 5))
    {
        m_Preferences.m_RendererBackend = aBackendValues[backendIndex];
        changed = true;
    }

    const char* apMsaaNames[] = { lang.Word("off"), "2x", "4x", "8x" };
    int msaaIndex = m_Preferences.m_MsaaSamples == 2 ? 1
        : m_Preferences.m_MsaaSamples == 4           ? 2
        : m_Preferences.m_MsaaSamples == 8           ? 3
                                                     : 0;
    ImGui::TextUnformatted(lang.Word("msaa_restart"));
    if (ImGui::Combo("##msaa", &msaaIndex, apMsaaNames, 4))
    {
        m_Preferences.m_MsaaSamples = msaaIndex == 1 ? 2 : msaaIndex == 2 ? 4 : msaaIndex == 3 ? 8 : 1;
        changed = true;
    }

    const char* apGpuNames[] = { lang.Word("gpu_preference_display"), lang.Word("gpu_preference_high_performance"),
                                 lang.Word("gpu_preference_low_power") };
    ImGui::TextUnformatted(lang.Word("gpu_preference_restart"));
    changed |= ImGui::Combo("##gpu_preference", &m_Preferences.m_GpuPreference, apGpuNames, 3);
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("%s", lang.Word("gpu_preference_tooltip"));
    }

    const char* apFilterNames[] = { lang.Word("nearest"), lang.Word("linear") };
    ImGui::TextUnformatted(lang.Word("texture_filtering_restart"));
    changed |= ImGui::Combo("##texture_filter", &m_Preferences.m_TextureFilter, apFilterNames, 2);

    float aBackgroundColor[3] = { m_Preferences.m_BackgroundRed / 255.0f, m_Preferences.m_BackgroundGreen / 255.0f,
                                  m_Preferences.m_BackgroundBlue / 255.0f };
    if (ImGui::ColorEdit3(lang.Word("scene_background"), aBackgroundColor))
    {
        m_Preferences.m_BackgroundRed = static_cast<int>(std::round(aBackgroundColor[0] * 255.0f));
        m_Preferences.m_BackgroundGreen = static_cast<int>(std::round(aBackgroundColor[1] * 255.0f));
        m_Preferences.m_BackgroundBlue = static_cast<int>(std::round(aBackgroundColor[2] * 255.0f));
        changed = true;
    }

    changed |= ImGui::Checkbox(lang.Word("enable_autosave"), &m_Preferences.m_AutosaveEnabled);
    changed |= ImGui::Checkbox(lang.Word("create_autosave_backup"), &m_Preferences.m_AutosaveBackupEnabled);
    ImGui::BeginDisabled(!m_Preferences.m_AutosaveEnabled);
    changed |= ImGui::SliderInt(lang.Word("autosave_interval"), &m_Preferences.m_AutosaveIntervalMinutes, 1, 60);
    ImGui::EndDisabled();
    ImGui::Separator();

    changed |= ImGui::Checkbox(lang.Word("enable_gizmo_snapping"), &m_Preferences.m_GizmoSnapEnabled);
    ImGui::BeginDisabled(!m_Preferences.m_GizmoSnapEnabled);
    changed |=
        ImGui::SliderFloat(lang.Word("translation_snap"), &m_Preferences.m_GizmoTranslationSnap, 0.01f, 10.0f, "%.2f");
    changed |=
        ImGui::SliderFloat(lang.Word("rotation_snap"), &m_Preferences.m_GizmoRotationSnap, 1.0f, 90.0f, "%.1f deg");
    changed |= ImGui::SliderFloat(lang.Word("scale_snap"), &m_Preferences.m_GizmoScaleSnap, 0.01f, 1.0f, "%.2f");
    ImGui::EndDisabled();

    changed |= ImGui::Checkbox(lang.Word("enable_shadows"), &m_Preferences.m_ShadowsEnabled);
    const char* apShadowSizes[] = { "512", "1024", "2048" };
    int shadowSizeIndex = m_Preferences.m_ShadowMapSize == 512 ? 0 : m_Preferences.m_ShadowMapSize == 2048 ? 2 : 1;
    if (ImGui::Combo(lang.Word("shadow_map_size_restart"), &shadowSizeIndex, apShadowSizes, 3))
    {
        m_Preferences.m_ShadowMapSize = shadowSizeIndex == 0 ? 512 : shadowSizeIndex == 2 ? 2048 : 1024;
        changed = true;
    }

    if (changed)
    {
        SetTargetFPS(m_Preferences.m_LimitFps ? m_Preferences.ResolveTargetFps() : 0);
    }
    return changed;
}

bool CEditor::DrawPreferencesInterfaceTab()
{
    SInterfaceStyleState& iface = m_Ui.m_InterfaceStyle;
    if (!iface.m_Initialized)
    {
        iface.m_BaseStyle = ImGui::GetStyle();
        iface.m_BaseScale = m_Preferences.m_InterfaceScale;
        iface.m_Initialized = true;
    }

    bool changed = false;
    changed |= ImGui::Checkbox(lang.Word("hierarchy"), &m_Preferences.m_ShowHierarchy);
    changed |= ImGui::Checkbox(lang.Word("inspector"), &m_Preferences.m_ShowInspector);
    changed |= ImGui::Checkbox(lang.Word("assets"), &m_Preferences.m_ShowAssets);
    changed |= ImGui::Checkbox(lang.Word("scene"), &m_Preferences.m_ShowScene);
    changed |= ImGui::Checkbox(lang.Word("vsync_restart"), &m_Preferences.m_VsyncEnabled);

    static const std::vector<SEditorTheme> s_vThemes = CThemeManager::GetAvailableThemes();
    const auto selectedTheme = std::find_if(s_vThemes.begin(), s_vThemes.end(),
                                            [this](const SEditorTheme& theme)
                                            {
                                                return theme.m_Id == m_Preferences.m_ThemeName;
                                            });
    const std::string preview = selectedTheme != s_vThemes.end()
        ? selectedTheme->m_Name
        : TextFormat(lang.Word("missing_theme"), m_Preferences.m_ThemeName.c_str());
    if (ImGui::BeginCombo(lang.Word("theme"), preview.c_str()))
    {
        for (const SEditorTheme& theme : s_vThemes)
        {
            const bool isSelected = theme.m_Id == m_Preferences.m_ThemeName;
            ImGui::PushID(theme.m_Id.c_str());
            if (ImGui::Selectable(theme.m_Name.c_str(), isSelected) && CThemeManager::Apply(theme.m_Id))
            {
                m_Preferences.m_ThemeName = theme.m_Id;
                m_Preferences.m_LightTheme = theme.m_Id == "quark-light";
                ImGui::GetStyle().ScaleAllSizes(m_Preferences.m_InterfaceScale);
                ImGui::GetStyle().FontScaleMain = m_Preferences.m_InterfaceScale * CThemeManager::GetAppliedFontScale();
                iface.m_BaseStyle = ImGui::GetStyle();
                iface.m_BaseScale = m_Preferences.m_InterfaceScale;
                changed = true;
            }
            if (isSelected)
            {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }

    changed |= ImGui::Checkbox(lang.Word("show_light_helpers"), &m_Preferences.m_ShowLightHelpers);
    changed |= ImGui::Checkbox(lang.Word("show_camera_frustum"), &m_Preferences.m_ShowCameras);
    changed |= ImGui::Checkbox(lang.Word("show_selection_visualization"), &m_Preferences.m_ShowSelectionVisualization);
    changed |= ImGui::SliderInt(lang.Word("asset_preview_size"), &m_Preferences.m_AssetPreviewSize, 32, 128);

    const char* apAssetFilterNames[] = { lang.Word("all"), lang.Word("images_models"), lang.Word("materials"),
                                         lang.Word("texture_metadata"), lang.Word("prefabs") };
    ImGui::TextUnformatted(lang.Word("asset_type_filter"));
    changed |= ImGui::Combo("##asset_type_filter", &m_Preferences.m_AssetFilter, apAssetFilterNames,
                            IM_ARRAYSIZE(apAssetFilterNames));

    float aSelectionColor[3] = { m_Preferences.m_SelectionRed / 255.0f, m_Preferences.m_SelectionGreen / 255.0f,
                                 m_Preferences.m_SelectionBlue / 255.0f };
    if (ImGui::ColorEdit3(lang.Word("selection_color"), aSelectionColor))
    {
        m_Preferences.m_SelectionRed = static_cast<int>(aSelectionColor[0] * 255.0f);
        m_Preferences.m_SelectionGreen = static_cast<int>(aSelectionColor[1] * 255.0f);
        m_Preferences.m_SelectionBlue = static_cast<int>(aSelectionColor[2] * 255.0f);
        changed = true;
    }

    float aWireframeColor[3] = { m_Preferences.m_WireframeRed / 255.0f, m_Preferences.m_WireframeGreen / 255.0f,
                                 m_Preferences.m_WireframeBlue / 255.0f };
    if (ImGui::ColorEdit3(lang.Word("wireframe_color"), aWireframeColor))
    {
        m_Preferences.m_WireframeRed = static_cast<int>(aWireframeColor[0] * 255.0f);
        m_Preferences.m_WireframeGreen = static_cast<int>(aWireframeColor[1] * 255.0f);
        m_Preferences.m_WireframeBlue = static_cast<int>(aWireframeColor[2] * 255.0f);
        changed = true;
    }

    float aBoundsColor[3] = { m_Preferences.m_BoundsRed / 255.0f, m_Preferences.m_BoundsGreen / 255.0f,
                              m_Preferences.m_BoundsBlue / 255.0f };
    if (ImGui::ColorEdit3(lang.Word("bounding_box_color"), aBoundsColor))
    {
        m_Preferences.m_BoundsRed = static_cast<int>(aBoundsColor[0] * 255.0f);
        m_Preferences.m_BoundsGreen = static_cast<int>(aBoundsColor[1] * 255.0f);
        m_Preferences.m_BoundsBlue = static_cast<int>(aBoundsColor[2] * 255.0f);
        changed = true;
    }

    if (ImGui::SliderFloat(lang.Word("interface_scale"), &m_Preferences.m_InterfaceScale, 0.75f, 2.0f, "%.2fx"))
    {
        ImGui::GetStyle() = iface.m_BaseStyle;
        ImGui::GetStyle().ScaleAllSizes(m_Preferences.m_InterfaceScale / iface.m_BaseScale);
        if (ImGui::GetStyle().SeparatorSize <= 0.0f)
        {
            ImGui::GetStyle().SeparatorSize = 1.0f;
        }
        if (ImGui::GetStyle().WindowBorderHoverPadding <= 0.0f)
        {
            ImGui::GetStyle().WindowBorderHoverPadding = 1.0f;
        }
        if (ImGui::GetStyle().WindowMinSize.x < 1.0f)
        {
            ImGui::GetStyle().WindowMinSize.x = 1.0f;
        }
        if (ImGui::GetStyle().WindowMinSize.y < 1.0f)
        {
            ImGui::GetStyle().WindowMinSize.y = 1.0f;
        }
        ImGui::GetStyle().FontScaleMain = m_Preferences.m_InterfaceScale * CThemeManager::GetAppliedFontScale();
        changed = true;
    }

    return changed;
}

void CEditor::DrawConfirmationModals()
{
    SModalState& modal = m_Ui.m_Modal;

    if (modal.m_PendingDelete.m_pEditor && modal.m_PendingDelete.m_pEntity)
    {
        std::string popupName = lang.Word("confirm_delete_title");
        popupName += "###ConfirmDelete";
        if (!ImGui::IsPopupOpen(popupName.c_str()))
        {
            ImGui::OpenPopup(popupName.c_str());
        }
        if (ImGui::BeginPopupModal(popupName.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted(lang.Word("delete_selected_entity"));
            if (ImGui::Button(lang.Word("delete")))
            {
                CEditor* pEditorToDelete = modal.m_PendingDelete.m_pEditor;
                CEntity* pEntityToDelete = modal.m_PendingDelete.m_pEntity;
                const bool deleteSelection = modal.m_PendingDelete.m_DeleteSelection;
                modal.m_PendingDelete.m_pEditor = nullptr;
                modal.m_PendingDelete.m_pEntity = nullptr;
                modal.m_PendingDelete.m_DeleteSelection = false;
                const bool previousConfirm = m_Preferences.m_ConfirmDelete;
                m_Preferences.m_ConfirmDelete = false;
                if (deleteSelection)
                {
                    pEditorToDelete->SaveState();
                    CSceneEntityCommands::EraseSelection(*pEditorToDelete);
                }
                else
                {
                    CSceneEntityCommands::Delete(*pEditorToDelete, pEntityToDelete);
                }
                m_Preferences.m_ConfirmDelete = previousConfirm;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button(lang.Word("cancel")))
            {
                modal.m_PendingDelete.m_pEditor = nullptr;
                modal.m_PendingDelete.m_pEntity = nullptr;
                modal.m_PendingDelete.m_DeleteSelection = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    if (modal.m_ShowExitConfirmation)
    {
        ImGui::OpenPopup(lang.Word("unsaved_changes"));
        modal.m_ShowExitConfirmation = false;
    }
    if (ImGui::BeginPopupModal(lang.Word("unsaved_changes"), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted(lang.Word("unsaved_scene_message"));
        if (ImGui::Button(lang.Word("save_and_exit")))
        {
            if (CPrefabStage::IsActive(*this))
            {
                CPrefabStage::Close(*this, true);
            }
            SaveActiveScene();
            m_ForceExit = true;
            RequestWindowClose();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(lang.Word("exit_without_saving")))
        {
            m_ForceExit = true;
            RequestWindowClose();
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

void CEditor::DrawBuildSettingsModal()
{
    const std::string modalId = std::string(lang.Word("build_settings")) + "###BuildSettingsModal";
    if (m_ShowBuildSettings)
    {
        ImGui::OpenPopup(modalId.c_str());
        m_ShowBuildSettings = false;
    }

    if (!ImGui::BeginPopupModal(modalId.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }

    ImGui::TextUnformatted(lang.Word("start_scene"));
    const char* pSelectedScene = m_BuildSettings.m_StartScene.c_str();
    if (ImGui::BeginCombo("##build_start_scene", pSelectedScene))
    {
        for (const std::string& sceneFile : m_vBuildSettingsSceneFiles)
        {
            const bool selected = sceneFile == m_BuildSettings.m_StartScene;
            if (ImGui::Selectable(sceneFile.c_str(), selected))
            {
                m_BuildSettings.m_StartScene = sceneFile;
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    ImGui::Spacing();
    ImGui::TextUnformatted(lang.Word("build_profile"));
    const char* pProfileName =
        m_BuildSettings.m_Profile == EProjectBuildProfile::DEBUG ? lang.Word("debug") : lang.Word("release");
    if (ImGui::BeginCombo("##build_profile", pProfileName))
    {
        if (ImGui::Selectable(lang.Word("debug"), m_BuildSettings.m_Profile == EProjectBuildProfile::DEBUG))
        {
            m_BuildSettings.m_Profile = EProjectBuildProfile::DEBUG;
        }
        if (ImGui::Selectable(lang.Word("release"), m_BuildSettings.m_Profile == EProjectBuildProfile::RELEASE))
        {
            m_BuildSettings.m_Profile = EProjectBuildProfile::RELEASE;
        }
        ImGui::EndCombo();
    }

    if (!m_BuildSettingsError.empty())
    {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", m_BuildSettingsError.c_str());
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (ImGui::Button(lang.Word("save"), ImVec2(100, 0)))
    {
        if (CProjectService::SaveBuildSettings(m_ProjectPath, m_BuildSettings))
        {
            m_BuildSettingsError.clear();
            SetStatusMessage(lang.Word("build_settings_saved"));
            m_BuildSettingsModalOpen = false;
            ImGui::CloseCurrentPopup();
        }
        else
        {
            m_BuildSettingsError = lang.Word("build_settings_save_error");
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(lang.Word("cancel"), ImVec2(100, 0)))
    {
        m_BuildSettingsError.clear();
        m_BuildSettingsModalOpen = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void CEditor::OpenSortingLayerSettings()
{
    m_ProjectSettingsTab = SORTING_LAYERS_TAB;
    m_ShowProjectSettings = true;
}

void CEditor::DrawCreate2DObjectMenu(int parentIndex)
{
    if (!ImGui::BeginMenu(lang.Word("n2d_object")))
    {
        return;
    }
    for (const char* pSprite : quark::CSpriteSystem::BUILTIN_SPRITES)
    {
        if (ImGui::MenuItem(pSprite))
        {
            SaveState();
            CEntity entity = CEntityFactory::Sprite(m_Scene, pSprite, parentIndex);
            m_Scene.m_vEntities.push_back(std::move(entity));
            const int entityIndex = static_cast<int>(m_Scene.m_vEntities.size()) - 1;
            DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
            m_Scene.SelectEntity(entityIndex, false);
        }
    }
    ImGui::Separator();
    if (ImGui::MenuItem(lang.Word("tilemap")))
    {
        SaveState();
        CEntity entity = CEntityFactory::Tilemap(m_Scene, parentIndex);
        m_Scene.m_vEntities.push_back(std::move(entity));
        const int entityIndex = static_cast<int>(m_Scene.m_vEntities.size()) - 1;
        DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
        m_Scene.SelectEntity(entityIndex, false);
    }
    ImGui::EndMenu();
}

void CEditor::AddCreatedCamera(int parentIndex)
{
    SaveState();
    CEntity entity = CEntityFactory::Camera(m_Scene, parentIndex);
    if (CCameraComponent* pCamera = entity.GetCameraComponent();
        pCamera && m_BuildSettings.m_Mode == EProjectMode::MODE_2D)
    {
        entity.GetTransformComponent()->m_Position = { 0.0f, 0.0f, 10.0f };
        entity.GetTransformComponent()->m_Rotation = { 0.0f, 0.0f, 0.0f };
        pCamera->m_Projection = ECameraProjection::ORTHOGRAPHIC;
        pCamera->m_ClearFlags = ECameraClearFlags::SOLID_COLOR;
    }
    m_Scene.m_vEntities.push_back(std::move(entity));
    const int entityIndex = static_cast<int>(m_Scene.m_vEntities.size()) - 1;
    DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, entityIndex);
    m_Scene.SelectEntity(entityIndex, false);
}

void CEditor::DrawSortingLayerSettings()
{
    quark::SSortingLayerSettings& layers = m_BuildSettings.m_SortingLayers;
    ImGui::TextUnformatted(lang.Word("sorting_layers"));
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::TextWrapped("%s", lang.Word("sorting_layers_hint"));
    ImGui::Spacing();

    const float buttonSize = ImGui::GetFrameHeight();
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    const size_t layerCount = layers.m_vLayers.size();
    size_t removedLayer = layerCount;
    size_t movedLayer = layerCount;
    size_t moveTarget = layerCount;
    for (size_t layer = 0; layer < layerCount; ++layer)
    {
        const quark::SSortingLayer& sortingLayer = layers.m_vLayers[layer];
        const bool isDefault = sortingLayer.m_Id == quark::DEFAULT_SORTING_LAYER_ID;
        ImGui::PushID(static_cast<int>(layer));
        ImGui::BeginDisabled(layer == 0);
        if (ImGui::ArrowButton("##up", ImGuiDir_Up))
        {
            movedLayer = layer;
            moveTarget = layer - 1;
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, spacing);
        ImGui::BeginDisabled(layer + 1 == layerCount);
        if (ImGui::ArrowButton("##down", ImGuiDir_Down))
        {
            movedLayer = layer;
            moveTarget = layer + 1;
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, spacing);
        ImGui::BeginDisabled(isDefault);
        std::array<char, 64> aBuffer = {};
        sortingLayer.m_Name.copy(aBuffer.data(), aBuffer.size() - 1);
        ImGui::SetNextItemWidth(-(buttonSize + spacing));
        if (ImGui::InputText("##name", aBuffer.data(), aBuffer.size()))
        {
            layers.Rename(sortingLayer.m_Id, aBuffer.data());
        }
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button("-", ImVec2(buttonSize, buttonSize)))
        {
            removedLayer = layer;
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    if (movedLayer < layerCount)
    {
        std::swap(layers.m_vLayers[movedLayer], layers.m_vLayers[moveTarget]);
    }
    if (removedLayer < layerCount)
    {
        layers.m_vLayers.erase(layers.m_vLayers.begin() + static_cast<std::ptrdiff_t>(removedLayer));
    }
    if (ImGui::Button(lang.Word("add_sorting_layer")))
    {
        layers.AddLayer("New Layer");
    }
}

void CEditor::DrawPhysicsLayerSettings()
{
    quark::physics::SPhysicsLayerSettings& layers = m_BuildSettings.m_PhysicsLayers;

    ImGui::Spacing();
    ImGui::SeparatorText(lang.Word("layers"));
    for (int layer = 0; layer < quark::physics::LAYER_COUNT; ++layer)
    {
        ImGui::PushID(layer);
        const std::string label = (layer < 10 ? " " : "") + std::to_string(layer);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label.c_str());
        ImGui::SameLine(40.0f);
        ImGui::SetNextItemWidth(-FLT_MIN);
        std::string& name = layers.m_aNames[static_cast<size_t>(layer)];
        if (quark::physics::SPhysicsLayerSettings::IsBuiltinLayer(layer))
        {
            ImGui::BeginDisabled();
            std::array<char, 64> aBuffer = {};
            name.copy(aBuffer.data(), aBuffer.size() - 1);
            ImGui::InputText("##layer_name", aBuffer.data(), aBuffer.size(), ImGuiInputTextFlags_ReadOnly);
            ImGui::EndDisabled();
        }
        else
        {
            std::array<char, 64> aBuffer = {};
            name.copy(aBuffer.data(), aBuffer.size() - 1);
            if (ImGui::InputText("##layer_name", aBuffer.data(), aBuffer.size()))
            {
                name = aBuffer.data();
            }
        }
        ImGui::PopID();
    }

    std::vector<int> vNamedLayers;
    for (int layer = 0; layer < quark::physics::LAYER_COUNT; ++layer)
    {
        if (!layers.m_aNames[static_cast<size_t>(layer)].empty())
        {
            vNamedLayers.push_back(layer);
        }
    }

    ImGui::Spacing();
    ImGui::SeparatorText(lang.Word("layer_collision_matrix"));
    const int columnCount = static_cast<int>(vNamedLayers.size()) + 1;
    const ImGuiTableFlags tableFlags =
        ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_HighlightHoveredColumn;
    if (vNamedLayers.empty() || !ImGui::BeginTable("##layer_matrix", columnCount, tableFlags))
    {
        return;
    }
    ImGui::TableSetupColumn("##layer_row_names", ImGuiTableColumnFlags_NoHide);
    for (auto it = vNamedLayers.rbegin(); it != vNamedLayers.rend(); ++it)
    {
        ImGui::TableSetupColumn(layers.m_aNames[static_cast<size_t>(*it)].c_str(),
                                ImGuiTableColumnFlags_AngledHeader | ImGuiTableColumnFlags_WidthFixed);
    }
    ImGui::TableAngledHeadersRow();
    for (size_t row = 0; row < vNamedLayers.size(); ++row)
    {
        const int rowLayer = vNamedLayers[row];
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(layers.m_aNames[static_cast<size_t>(rowLayer)].c_str());
        for (size_t column = 0; column + row < vNamedLayers.size(); ++column)
        {
            const int columnLayer = vNamedLayers[vNamedLayers.size() - 1 - column];
            ImGui::TableSetColumnIndex(static_cast<int>(column) + 1);
            ImGui::PushID(rowLayer * quark::physics::LAYER_COUNT + columnLayer);
            bool collide = layers.CanCollide(rowLayer, columnLayer);
            if (ImGui::Checkbox("##collide", &collide))
            {
                layers.SetCollision(rowLayer, columnLayer, collide);
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s / %s", layers.m_aNames[static_cast<size_t>(rowLayer)].c_str(),
                                  layers.m_aNames[static_cast<size_t>(columnLayer)].c_str());
            }
            ImGui::PopID();
        }
    }
    ImGui::EndTable();
}

void CEditor::DrawProjectSettingsModal()
{
    const std::string modalId = std::string(lang.Word("project_settings")) + "###ProjectSettingsModal";
    if (m_ShowProjectSettings)
    {
        ImGui::OpenPopup(modalId.c_str());
        m_ShowProjectSettings = false;
    }

    ImGui::SetNextWindowSize(ImVec2(760.0f, 460.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::BeginPopupModal(modalId.c_str(), nullptr))
    {
        return;
    }

    const float footerHeight = ImGui::GetFrameHeightWithSpacing() + 14.0f;
    ImGui::BeginChild("##project_settings_body", ImVec2(0.0f, -footerHeight), false);

    ImGui::BeginChild("##project_settings_categories", ImVec2(145.0f, 0.0f), true);
    const char* apCategories[] = { lang.Word("player"), lang.Word("graphics"), lang.Word("physics"), lang.Word("input"),
                                   lang.Word("sorting_layers") };
    for (int i = 0; i < IM_ARRAYSIZE(apCategories); ++i)
    {
        if (ImGui::Selectable(apCategories[i], m_ProjectSettingsTab == i))
        {
            m_ProjectSettingsTab = i;
        }
    }
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("##project_settings_content", ImVec2(0.0f, 0.0f), true);
    if (m_ProjectSettingsTab == 0)
    {
        ImGui::TextUnformatted(lang.Word("player_settings"));
        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::BeginCombo(lang.Word("project_type"), CProjectService::GetModeName(m_BuildSettings.m_Mode)))
        {
            for (const EProjectMode mode : { EProjectMode::MODE_3D, EProjectMode::MODE_2D })
            {
                if (ImGui::Selectable(CProjectService::GetModeName(mode), mode == m_BuildSettings.m_Mode) &&
                    mode != m_BuildSettings.m_Mode)
                {
                    CProjectService::ApplyModeDefaults(mode, m_BuildSettings);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("%s", lang.Word("project_type_hint"));

        char aProductBuf[128] = {};
        std::snprintf(aProductBuf, sizeof(aProductBuf), "%s", m_BuildSettings.m_ProductName.c_str());
        if (ImGui::InputText(lang.Word("product_name_exe"), aProductBuf, sizeof(aProductBuf)))
        {
            m_BuildSettings.m_ProductName = aProductBuf;
        }

        char aCompanyBuf[128] = {};
        std::snprintf(aCompanyBuf, sizeof(aCompanyBuf), "%s", m_BuildSettings.m_CompanyName.c_str());
        if (ImGui::InputText(lang.Word("company_name"), aCompanyBuf, sizeof(aCompanyBuf)))
        {
            m_BuildSettings.m_CompanyName = aCompanyBuf;
        }

        char aVersionBuf[64] = {};
        std::snprintf(aVersionBuf, sizeof(aVersionBuf), "%s", m_BuildSettings.m_Version.c_str());
        if (ImGui::InputText(lang.Word("version"), aVersionBuf, sizeof(aVersionBuf)))
        {
            m_BuildSettings.m_Version = aVersionBuf;
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextUnformatted(lang.Word("application_icon"));
        ImGui::Spacing();

        ImGui::TextUnformatted(lang.Word("default_icon_ico"));
        ImGui::SameLine();
        if (m_BuildSettings.m_IconPath.empty())
        {
            ImGui::TextDisabled("%s", lang.Word("none"));
        }
        else
        {
            ImGui::TextDisabled("%s", m_BuildSettings.m_IconPath.c_str());
        }

        if (ImGui::Button(lang.Word("choose_icon")))
        {
            static constexpr char s_aIconFilter[] = "ICO Files\0*.ico\0All Files\0*.*\0\0";
            const std::string selectedIcon = CDesktopIntegration::OpenFileDialog("ICO Files", s_aIconFilter);
            if (!selectedIcon.empty())
            {
                const std::filesystem::path projectRoot = CProjectService::ResolveRoot(m_ProjectPath);
                const std::filesystem::path iconDestination = projectRoot / "game_icon.ico";
                std::error_code error;
                if (std::filesystem::absolute(selectedIcon).lexically_normal() !=
                    std::filesystem::absolute(iconDestination).lexically_normal())
                {
                    std::filesystem::copy_file(selectedIcon, iconDestination,
                                               std::filesystem::copy_options::overwrite_existing, error);
                }
                if (error)
                {
                    m_ProjectSettingsError = "Could not copy the game icon: " + error.message();
                }
                else
                {
                    m_BuildSettings.m_IconPath = "game_icon.ico";
                    m_ProjectSettingsError.clear();
                }
            }
        }
        ImGui::SameLine();
        if (ImGui::Button(lang.Word("clear_icon")))
        {
            m_BuildSettings.m_IconPath.clear();
            m_ProjectSettingsError.clear();
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextUnformatted(lang.Word("resolution_and_presentation"));
        ImGui::Spacing();

        ImGui::InputInt(lang.Word("default_screen_width"), &m_BuildSettings.m_WindowWidth, 16, 128);
        ImGui::InputInt(lang.Word("default_screen_height"), &m_BuildSettings.m_WindowHeight, 16, 128);
        m_BuildSettings.m_WindowWidth = std::clamp(m_BuildSettings.m_WindowWidth, 320, 7680);
        m_BuildSettings.m_WindowHeight = std::clamp(m_BuildSettings.m_WindowHeight, 240, 4320);
        ImGui::Checkbox(lang.Word("fullscreen_mode"), &m_BuildSettings.m_Fullscreen);
        ImGui::Checkbox(lang.Word("resizable_window"), &m_BuildSettings.m_ResizableWindow);
    }
    else if (m_ProjectSettingsTab == 1)
    {
        ImGui::TextUnformatted(lang.Word("graphics_and_rendering_build"));
        ImGui::Separator();
        ImGui::Spacing();

        const char* apProjectBackendNames[] = { lang.Word("auto"), "OpenGL", "Vulkan", "Direct3D 11", "Direct3D 12" };
        m_BuildSettings.m_RendererBackend = std::clamp(m_BuildSettings.m_RendererBackend, 0, 4);
        ImGui::Combo(lang.Word("renderer_backend"), &m_BuildSettings.m_RendererBackend, apProjectBackendNames, 5);
        ImGui::Checkbox(lang.Word("runtime_console"), &m_BuildSettings.m_ConsoleEnabled);
        ImGui::Spacing();

        ImGui::Checkbox(lang.Word("procedural_skybox"), &m_BuildSettings.m_SkyboxEnabled);
        ImGui::Checkbox(lang.Word("aces_tone_mapping"), &m_BuildSettings.m_ToneMappingEnabled);
        ImGui::SliderFloat(lang.Word("exposure"), &m_BuildSettings.m_Exposure, 0.2f, 3.0f, "%.2f");
        ImGui::SliderFloat(lang.Word("bloom_strength"), &m_BuildSettings.m_BloomStrength, 0.0f, 1.5f, "%.2f");
        ImGui::Spacing();
        ImGui::Checkbox(lang.Word("enable_shadows"), &m_BuildSettings.m_ShadowsEnabled);
        ImGui::SliderFloat(lang.Word("shadow_bias"), &m_BuildSettings.m_ShadowBias, 0.0001f, 0.05f, "%.4f");
        const char* apFilterNames[] = { lang.Word("bilinear_2x2"), lang.Word("poisson_8tap"),
                                        lang.Word("poisson_16tap") };
        ImGui::Combo(lang.Word("shadow_filtering"), &m_BuildSettings.m_ShadowFilterQuality, apFilterNames, 3);
        ImGui::Checkbox(lang.Word("vsync"), &m_BuildSettings.m_VsyncEnabled);
    }
    else if (m_ProjectSettingsTab == 2)
    {
        ImGui::TextUnformatted(lang.Word("physics"));
        ImGui::Separator();
        ImGui::Spacing();

        float aGravity[3] = { m_BuildSettings.m_Gravity.x, m_BuildSettings.m_Gravity.y, m_BuildSettings.m_Gravity.z };
        if (ImGui::DragFloat3(lang.Word("gravity"), aGravity, 0.1f, -100.0f, 100.0f, "%.2f"))
        {
            m_BuildSettings.m_Gravity = { aGravity[0], aGravity[1], aGravity[2] };
        }
        ImGui::SliderFloat(lang.Word("fixed_timestep"), &m_BuildSettings.m_FixedTimestep, 0.005f, 0.05f, "%.4f s");
        DrawPhysicsLayerSettings();
    }
    else if (m_ProjectSettingsTab == SORTING_LAYERS_TAB)
    {
        DrawSortingLayerSettings();
    }
    else if (m_ProjectSettingsTab == 3)
    {
        static int s_RebindActionIndex = -1;
        static int s_RebindBindingIndex = -1;
        static int s_RebindStartFrame = -1;
        static char s_aNewActionName[64] = {};

        ImGui::TextUnformatted(lang.Word("input_actions"));
        ImGui::SameLine();
        const int gpCount = GetGamepadCount();
        ImGui::TextDisabled("(%s: %d)", lang.Word("gamepads_connected"), gpCount);
        ImGui::Separator();
        ImGui::Spacing();

        if (s_RebindActionIndex >= 0 &&
            s_RebindActionIndex < static_cast<int>(m_BuildSettings.m_vInputActions.size()) &&
            ImGui::GetFrameCount() > s_RebindStartFrame)
        {
            auto& vBindings = m_BuildSettings.m_vInputActions[s_RebindActionIndex].m_vBindings;
            if (s_RebindBindingIndex >= 0 && s_RebindBindingIndex < static_cast<int>(vBindings.size()))
            {
                bool captured = false;
                SInputBinding newBinding;

                if (IsKeyPressed(KEY_ESCAPE))
                {
                    s_RebindActionIndex = -1;
                    s_RebindBindingIndex = -1;
                }
                else
                {
                    for (int key = KEY_A; key <= KEY_Z && !captured; ++key)
                    {
                        if (IsKeyPressed(static_cast<KeyboardKey>(key)))
                        {
                            newBinding.m_Type = EInputBindingType::KEY;
                            newBinding.m_Code = key;
                            captured = true;
                        }
                    }
                    for (int key = KEY_ZERO; key <= KEY_NINE && !captured; ++key)
                    {
                        if (IsKeyPressed(static_cast<KeyboardKey>(key)))
                        {
                            newBinding.m_Type = EInputBindingType::KEY;
                            newBinding.m_Code = key;
                            captured = true;
                        }
                    }
                    for (int key = KEY_F1; key <= KEY_F12 && !captured; ++key)
                    {
                        if (IsKeyPressed(static_cast<KeyboardKey>(key)))
                        {
                            newBinding.m_Type = EInputBindingType::KEY;
                            newBinding.m_Code = key;
                            captured = true;
                        }
                    }
                    if (!captured)
                    {
                        static constexpr int aSpecialKeys[] = {
                            KEY_SPACE,       KEY_ENTER,        KEY_TAB,           KEY_BACKSPACE, KEY_DELETE,
                            KEY_INSERT,      KEY_HOME,         KEY_END,           KEY_PAGE_UP,   KEY_PAGE_DOWN,
                            KEY_UP,          KEY_DOWN,         KEY_LEFT,          KEY_RIGHT,     KEY_LEFT_SHIFT,
                            KEY_RIGHT_SHIFT, KEY_LEFT_CONTROL, KEY_RIGHT_CONTROL, KEY_LEFT_ALT,  KEY_RIGHT_ALT,
                            KEY_APOSTROPHE,  KEY_COMMA,        KEY_MINUS,         KEY_PERIOD,    KEY_SLASH,
                            KEY_SEMICOLON,   KEY_EQUAL,        KEY_LEFT_BRACKET,  KEY_BACKSLASH, KEY_RIGHT_BRACKET,
                            KEY_GRAVE
                        };
                        for (int specialKey : aSpecialKeys)
                        {
                            if (IsKeyPressed(static_cast<KeyboardKey>(specialKey)))
                            {
                                newBinding.m_Type = EInputBindingType::KEY;
                                newBinding.m_Code = specialKey;
                                captured = true;
                                break;
                            }
                        }
                    }

                    if (!captured)
                    {
                        static constexpr int aMouseBtns[] = { MOUSE_BUTTON_LEFT, MOUSE_BUTTON_RIGHT,
                                                              MOUSE_BUTTON_MIDDLE, MOUSE_BUTTON_SIDE,
                                                              MOUSE_BUTTON_EXTRA };
                        for (int mb : aMouseBtns)
                        {
                            if (IsMouseButtonPressed(static_cast<MouseButton>(mb)))
                            {
                                newBinding.m_Type = EInputBindingType::MOUSE_BUTTON;
                                newBinding.m_Code = mb;
                                captured = true;
                                break;
                            }
                        }
                    }

                    if (!captured)
                    {
                        for (int gp = 0; gp < 4 && !captured; ++gp)
                        {
                            if (!IsGamepadAvailable(gp))
                            {
                                continue;
                            }
                            for (int btn = GAMEPAD_BUTTON_LEFT_FACE_UP; btn < GAMEPAD_BUTTON_COUNT; ++btn)
                            {
                                if (IsGamepadButtonPressed(gp, btn))
                                {
                                    newBinding.m_Type = EInputBindingType::GAMEPAD_BUTTON;
                                    newBinding.m_Code = btn;
                                    newBinding.m_GamepadIndex = gp;
                                    captured = true;
                                    break;
                                }
                            }
                        }
                    }

                    if (captured)
                    {
                        vBindings[static_cast<size_t>(s_RebindBindingIndex)] = newBinding;
                        s_RebindActionIndex = -1;
                        s_RebindBindingIndex = -1;
                    }
                }
            }
            else
            {
                s_RebindActionIndex = -1;
                s_RebindBindingIndex = -1;
            }
        }

        ImGui::SetNextItemWidth(180.0f);
        ImGui::InputTextWithHint("##new_action_name", lang.Word("new_action_hint"), s_aNewActionName,
                                 sizeof(s_aNewActionName));
        ImGui::SameLine();
        if (ImGui::Button(lang.Word("add_action")) && s_aNewActionName[0] != '\0')
        {
            bool exists = false;
            for (const auto& existing : m_BuildSettings.m_vInputActions)
            {
                if (existing.m_Name == s_aNewActionName)
                {
                    exists = true;
                    break;
                }
            }
            if (!exists)
            {
                SInputAction created;
                created.m_Name = s_aNewActionName;
                created.m_vBindings.push_back({ EInputBindingType::KEY, KEY_SPACE, 0 });
                m_BuildSettings.m_vInputActions.push_back(std::move(created));
            }
            s_aNewActionName[0] = '\0';
        }
        ImGui::SameLine();
        if (ImGui::Button(lang.Word("reset_defaults")))
        {
            m_BuildSettings.m_vInputActions = CInputMap::CreateDefaultActions();
            s_RebindActionIndex = -1;
            s_RebindBindingIndex = -1;
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        int actionToErase = -1;
        for (int actionIdx = 0; actionIdx < static_cast<int>(m_BuildSettings.m_vInputActions.size()); ++actionIdx)
        {
            SInputAction& action = m_BuildSettings.m_vInputActions[actionIdx];
            ImGui::PushID(actionIdx);

            ImGui::AlignTextToFramePadding();
            ImGui::Text("%s", action.m_Name.c_str());
            ImGui::SameLine(135.0f);

            int bindingToErase = -1;
            for (int bIdx = 0; bIdx < static_cast<int>(action.m_vBindings.size()); ++bIdx)
            {
                ImGui::PushID(bIdx);
                const bool isRebinding = (s_RebindActionIndex == actionIdx && s_RebindBindingIndex == bIdx);
                const std::string btnLabel = isRebinding ? std::string(lang.Word("press_any_input"))
                                                         : CInputMap::GetBindingDisplayName(action.m_vBindings[bIdx]);

                if (isRebinding)
                {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.85f, 0.45f, 0.12f, 1.0f));
                }
                if (ImGui::Button(btnLabel.c_str()))
                {
                    s_RebindActionIndex = actionIdx;
                    s_RebindBindingIndex = bIdx;
                    s_RebindStartFrame = ImGui::GetFrameCount();
                }
                if (isRebinding)
                {
                    ImGui::PopStyleColor();
                }

                ImGui::SameLine(0.0f, 2.0f);
                if (ImGui::SmallButton("x"))
                {
                    bindingToErase = bIdx;
                }
                ImGui::SameLine(0.0f, 8.0f);
                ImGui::PopID();
            }

            if (bindingToErase >= 0)
            {
                action.m_vBindings.erase(action.m_vBindings.begin() + bindingToErase);
                if (s_RebindActionIndex == actionIdx)
                {
                    s_RebindActionIndex = -1;
                    s_RebindBindingIndex = -1;
                }
            }

            if (ImGui::SmallButton("+"))
            {
                action.m_vBindings.push_back({ EInputBindingType::KEY, KEY_SPACE, 0 });
                s_RebindActionIndex = actionIdx;
                s_RebindBindingIndex = static_cast<int>(action.m_vBindings.size()) - 1;
                s_RebindStartFrame = ImGui::GetFrameCount();
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(lang.Word("delete")))
            {
                actionToErase = actionIdx;
            }

            ImGui::PopID();
        }

        if (actionToErase >= 0)
        {
            m_BuildSettings.m_vInputActions.erase(m_BuildSettings.m_vInputActions.begin() + actionToErase);
            s_RebindActionIndex = -1;
            s_RebindBindingIndex = -1;
        }
    }

    if (!m_ProjectSettingsError.empty())
    {
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", m_ProjectSettingsError.c_str());
    }

    ImGui::EndChild();
    ImGui::EndChild();

    ImGui::Separator();
    ImGui::Spacing();
    if (ImGui::Button(lang.Word("save"), ImVec2(100.0f, 0.0f)))
    {
        m_BuildSettings.m_SortingLayers.FromJson(m_BuildSettings.m_SortingLayers.ToJson());
        if (CProjectService::SaveBuildSettings(m_ProjectPath, m_BuildSettings))
        {
            CProjectService::ApplyAssetSettings(m_BuildSettings.m_Mode, m_BuildSettings.m_SortingLayers);
            RequestSceneRedraw();
            quark::script::CScriptEngine::Get().SetPhysicsSettings(m_BuildSettings.m_Gravity,
                                                                   m_BuildSettings.m_FixedTimestep);
            quark::script::CScriptEngine::Get().SetPhysicsLayers(m_BuildSettings.m_PhysicsLayers);
            quark::script::CScriptEngine::Get().SetInputActions(m_BuildSettings.m_vInputActions);
            m_ProjectSettingsError.clear();
            SetStatusMessage(lang.Word("project_settings_saved"));
            ImGui::CloseCurrentPopup();
        }
        else
        {
            m_ProjectSettingsError = lang.Word("project_settings_save_error");
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(lang.Word("close"), ImVec2(100.0f, 0.0f)))
    {
        m_ProjectSettingsError.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void CEditor::StartBuild(bool runAfterBuild)
{
    if (m_BuildInProgress)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_BuildConsoleMutex);
        m_vBuildConsoleLines.clear();
    }
    m_ShowBuildConsole = true;
    if (!CProjectService::LoadBuildSettings(m_ProjectPath, m_BuildSettings))
    {
        m_StatusMessage = lang.Word("build_failed_no_settings");
        std::lock_guard<std::mutex> lock(m_BuildConsoleMutex);
        m_vBuildConsoleLines.emplace_back(m_StatusMessage);
        return;
    }

    const std::string projectPath = m_ProjectPath;
    const std::string sceneDocument = quark::CSceneDocument::Serialize(m_Scene);
    const CPreferences preferences = m_Preferences;
    const SProjectBuildSettings buildSettings = m_BuildSettings;
    m_BuildInProgress = true;
    m_StatusMessage = runAfterBuild ? lang.Word("building_and_launching_game") : lang.Word("building_game");
    {
        std::lock_guard<std::mutex> lock(m_BuildConsoleMutex);
        m_vBuildConsoleLines.emplace_back("Build started");
    }

    try
    {
        m_BuildFuture = std::async(
            std::launch::async,
            [this, runAfterBuild, projectPath, sceneDocument, preferences, buildSettings]()
            {
                SBuildTaskResult result;
                const CRuntimeBuilder::FProgressCallback pfnProgressCallback = [this](const std::string& line)
                {
                    std::lock_guard<std::mutex> lock(m_BuildConsoleMutex);
                    m_vBuildConsoleLines.push_back(line);
                };
                result.m_Succeeded = runAfterBuild
                    ? CRuntimeBuilder::BuildAndRun(projectPath, sceneDocument, preferences, buildSettings,
                                                   result.m_OutputPath, result.m_ErrorMessage, pfnProgressCallback)
                    : CRuntimeBuilder::Build(projectPath, sceneDocument, preferences, buildSettings,
                                             result.m_OutputPath, result.m_ErrorMessage, pfnProgressCallback);
                return result;
            });
    }
    catch (const std::exception& exception)
    {
        m_BuildInProgress = false;
        m_StatusMessage = std::string(lang.Word("could_not_start_build")) + exception.what();
        std::lock_guard<std::mutex> lock(m_BuildConsoleMutex);
        m_vBuildConsoleLines.push_back(m_StatusMessage);
    }
}

void CEditor::PollBuild()
{
    if (!m_BuildFuture.valid() || m_BuildFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
    {
        return;
    }

    SBuildTaskResult result;
    try
    {
        result = m_BuildFuture.get();
    }
    catch (const std::exception& exception)
    {
        result.m_ErrorMessage = exception.what();
    }
    m_BuildInProgress = false;
    if (result.m_Succeeded)
    {
        m_LastBuildOutputPath = result.m_OutputPath;
        m_StatusMessage = TextFormat(lang.Word("build_completed_n"), result.m_OutputPath.c_str());
    }
    else
    {
        m_LastBuildOutputPath.clear();
        m_StatusMessage = TextFormat(lang.Word("build_failed_n"), result.m_ErrorMessage.c_str());
    }
    {
        std::lock_guard<std::mutex> lock(m_BuildConsoleMutex);
        m_vBuildConsoleLines.push_back(m_StatusMessage);
    }
}

void CEditor::DrawBuildConsole()
{
    if (!m_ShowBuildConsole)
    {
        return;
    }

    if (ImGui::Begin(lang.Word("build_console"), &m_ShowBuildConsole))
    {
        if (m_BuildInProgress)
        {
            ImGui::TextUnformatted(lang.Word("build_in_progress"));
        }
        else
        {
            ImGui::TextUnformatted(lang.Word("build_finished"));
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(lang.Word("clear")))
        {
            std::lock_guard<std::mutex> lock(m_BuildConsoleMutex);
            m_vBuildConsoleLines.clear();
        }
        if (!m_BuildInProgress && !m_LastBuildOutputPath.empty())
        {
            ImGui::SameLine();
            if (ImGui::SmallButton(lang.Word("open_build_folder")))
            {
#ifdef _WIN32
                ShellExecuteA(nullptr, "open", m_LastBuildOutputPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__APPLE__)
                const std::string cmd = "open \"" + m_LastBuildOutputPath + "\" &";
                std::system(cmd.c_str());
#else
                const std::string cmd = "xdg-open \"" + m_LastBuildOutputPath + "\" &";
                std::system(cmd.c_str());
#endif
            }
        }
        ImGui::Separator();
        ImGui::BeginChild("##build_console_output", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);
        std::vector<std::string> vConsoleLines;
        {
            std::lock_guard<std::mutex> lock(m_BuildConsoleMutex);
            vConsoleLines = m_vBuildConsoleLines;
        }
        for (const std::string& line : vConsoleLines)
        {
            ImGui::TextUnformatted(line.c_str());
        }
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
        {
            ImGui::SetScrollHereY(1.0f);
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

void CEditor::RecordProfilerSample(const SProfilerFrameStats& stats)
{
    m_LastProfilerStats = stats;
    m_aProfilerFpsHistory[static_cast<size_t>(m_ProfilerHistoryCursor)] = stats.m_Fps;
    m_aProfilerFrameTimeHistory[static_cast<size_t>(m_ProfilerHistoryCursor)] = stats.m_FrameTimeMs;
    m_aProfilerDrawCallHistory[static_cast<size_t>(m_ProfilerHistoryCursor)] = static_cast<float>(stats.m_DrawCalls);
    m_aProfilerRamHistory[static_cast<size_t>(m_ProfilerHistoryCursor)] = stats.m_RamUsedMb;
    m_aProfilerVramHistory[static_cast<size_t>(m_ProfilerHistoryCursor)] = stats.m_VramUsedMb;
    m_ProfilerHistoryCursor = (m_ProfilerHistoryCursor + 1) % static_cast<int>(m_aProfilerFpsHistory.size());
}

void CEditor::DrawConsoleWindow()
{
    if (!m_ShowConsole)
    {
        return;
    }

    if (ImGui::Begin(lang.Word("console"), &m_ShowConsole))
    {
        auto& scriptEngine = quark::script::CScriptEngine::Get();
        const std::vector<quark::script::SScriptLogEntry> vLogs = scriptEngine.GetLogs();

        int infoCount = 0;
        int warnCount = 0;
        int errorCount = 0;
        for (const auto& entry : vLogs)
        {
            if (entry.m_Level == quark::script::EScriptLogLevel::INFO)
            {
                ++infoCount;
            }
            else if (entry.m_Level == quark::script::EScriptLogLevel::WARNING)
            {
                ++warnCount;
            }
            else if (entry.m_Level == quark::script::EScriptLogLevel::ERR)
            {
                ++errorCount;
            }
        }

        if (ImGui::SmallButton(lang.Word("clear")))
        {
            scriptEngine.ClearLogs();
        }
        ImGui::SameLine(0.0f, 12.0f);
        ImGui::PushID("console_info");
        ImGui::Checkbox(TextFormat("%s (%d)", lang.Word("info"), infoCount), &m_ConsoleShowInfo);
        ImGui::PopID();
        ImGui::SameLine(0.0f, 12.0f);
        ImGui::PushID("console_warn");
        ImGui::Checkbox(TextFormat("%s (%d)", lang.Word("warnings"), warnCount), &m_ConsoleShowWarn);
        ImGui::PopID();
        ImGui::SameLine(0.0f, 12.0f);
        ImGui::PushID("console_err");
        ImGui::Checkbox(TextFormat("%s (%d)", lang.Word("errors"), errorCount), &m_ConsoleShowError);
        ImGui::PopID();
        ImGui::SameLine(0.0f, 12.0f);
        ImGui::Checkbox(lang.Word("collapse"), &m_ConsoleCollapse);
        ImGui::SameLine(0.0f, 12.0f);
        ImGui::Checkbox(lang.Word("clear_on_play"), &m_ConsoleClearOnPlay);
        ImGui::SameLine(0.0f, 12.0f);
        ImGui::Checkbox(lang.Word("auto_scroll"), &m_ConsoleAutoScroll);
        ImGui::SameLine(0.0f, 12.0f);
        ImGui::SetNextItemWidth(200.0f);
        ImGui::InputTextWithHint("##console_search", lang.Word("filter_logs"), m_aConsoleSearch,
                                 sizeof(m_aConsoleSearch));

        ImGui::Separator();
        ImGui::BeginChild("##console_scroll_region", ImVec2(0.0f, 0.0f), false, ImGuiWindowFlags_HorizontalScrollbar);

        std::string filterLower(m_aConsoleSearch);
        std::transform(filterLower.begin(), filterLower.end(), filterLower.begin(),
                       [](unsigned char c)
                       {
                           return static_cast<char>(std::tolower(c));
                       });

        struct SDisplayLogEntry
        {
            quark::script::EScriptLogLevel m_Level = quark::script::EScriptLogLevel::INFO;
            std::string m_Message;
            int m_Count = 1;
        };

        std::vector<SDisplayLogEntry> vDisplay;
        vDisplay.reserve(vLogs.size());
        std::unordered_map<std::string, size_t> collapsedLookup;

        for (const auto& entry : vLogs)
        {
            if (entry.m_Level == quark::script::EScriptLogLevel::INFO && !m_ConsoleShowInfo)
            {
                continue;
            }
            if (entry.m_Level == quark::script::EScriptLogLevel::WARNING && !m_ConsoleShowWarn)
            {
                continue;
            }
            if (entry.m_Level == quark::script::EScriptLogLevel::ERR && !m_ConsoleShowError)
            {
                continue;
            }

            if (!filterLower.empty())
            {
                std::string msgLower = entry.m_Message;
                std::transform(msgLower.begin(), msgLower.end(), msgLower.begin(),
                               [](unsigned char c)
                               {
                                   return static_cast<char>(std::tolower(c));
                               });
                if (msgLower.find(filterLower) == std::string::npos)
                {
                    continue;
                }
            }

            if (m_ConsoleCollapse)
            {
                const std::string key = std::to_string(static_cast<int>(entry.m_Level)) + ":" + entry.m_Message;
                auto it = collapsedLookup.find(key);
                if (it != collapsedLookup.end())
                {
                    ++vDisplay[it->second].m_Count;
                    continue;
                }
                collapsedLookup[key] = vDisplay.size();
            }
            vDisplay.push_back({ entry.m_Level, entry.m_Message, 1 });
        }

        auto tryParseErrorLocation = [&](const std::string& msg, std::string& outFile, int& outLine) -> bool
        {
            auto resolveExistingFile = [&](const std::string& rawPath) -> std::string
            {
                std::string cleaned = rawPath;
                while (!cleaned.empty() &&
                       (cleaned.front() == ' ' || cleaned.front() == '\t' || cleaned.front() == '"' ||
                        cleaned.front() == '\''))
                {
                    cleaned.erase(cleaned.begin());
                }
                while (!cleaned.empty() &&
                       (cleaned.back() == ' ' || cleaned.back() == '\t' || cleaned.back() == '"' ||
                        cleaned.back() == '\''))
                {
                    cleaned.pop_back();
                }
                if (cleaned.empty())
                {
                    return {};
                }
                std::error_code ec;
                std::filesystem::path candidate(cleaned);
                if (std::filesystem::is_regular_file(candidate, ec) && !ec)
                {
                    return candidate.string();
                }
                if (!m_ProjectPath.empty())
                {
                    std::filesystem::path rel1 = std::filesystem::path(m_ProjectPath) / candidate;
                    if (std::filesystem::is_regular_file(rel1, ec) && !ec)
                    {
                        return rel1.string();
                    }
                    std::filesystem::path rel2 = std::filesystem::path(m_ProjectPath) / "resources" / candidate;
                    if (std::filesystem::is_regular_file(rel2, ec) && !ec)
                    {
                        return rel2.string();
                    }
                }
                return {};
            };

            static const char* const aExts[] = { ".cpp", ".hpp", ".cc", ".cxx", ".h", ".c" };
            for (const char* pExt : aExts)
            {
                const size_t extLen = std::strlen(pExt);
                size_t searchPos = 0;
                while ((searchPos = msg.find(pExt, searchPos)) != std::string::npos)
                {
                    const size_t afterExt = searchPos + extLen;
                    if (afterExt < msg.size() && (msg[afterExt] == '(' || msg[afterExt] == ':'))
                    {
                        size_t numStart = afterExt + 1;
                        size_t numEnd = numStart;
                        while (numEnd < msg.size() && std::isdigit(static_cast<unsigned char>(msg[numEnd])))
                        {
                            ++numEnd;
                        }
                        if (numEnd > numStart)
                        {
                            const int lineNum = std::atoi(msg.substr(numStart, numEnd - numStart).c_str());
                            size_t pathStart = searchPos;
                            while (pathStart > 0 && msg[pathStart - 1] != '\n' && msg[pathStart - 1] != '\r')
                            {
                                --pathStart;
                            }
                            const std::string rawPath = msg.substr(pathStart, afterExt - pathStart);
                            const std::string resolved = resolveExistingFile(rawPath);
                            if (!resolved.empty())
                            {
                                outFile = resolved;
                                outLine = lineNum;
                                return true;
                            }
                        }
                    }
                    searchPos = afterExt;
                }
            }
            return false;
        };

        for (size_t i = 0; i < vDisplay.size(); ++i)
        {
            const SDisplayLogEntry& entry = vDisplay[i];
            ImVec4 color = ImVec4(0.86f, 0.88f, 0.92f, 1.0f);
            const char* pPrefix = "[INFO]";
            if (entry.m_Level == quark::script::EScriptLogLevel::WARNING)
            {
                color = ImVec4(0.98f, 0.80f, 0.28f, 1.0f);
                pPrefix = "[WARN]";
            }
            else if (entry.m_Level == quark::script::EScriptLogLevel::ERR)
            {
                color = ImVec4(0.98f, 0.36f, 0.36f, 1.0f);
                pPrefix = "[ERROR]";
            }

            std::string errorFile;
            int errorLine = 0;
            const bool hasErrorLoc = (entry.m_Level != quark::script::EScriptLogLevel::INFO) &&
                tryParseErrorLocation(entry.m_Message, errorFile, errorLine);

            std::string lineText = (entry.m_Count > 1)
                ? (std::string(pPrefix) + " [x" + std::to_string(entry.m_Count) + "] " + entry.m_Message)
                : (std::string(pPrefix) + " " + entry.m_Message);

            ImGui::PushID(static_cast<int>(i));
            if (hasErrorLoc)
            {
                const std::string jumpLabel =
                    std::filesystem::path(errorFile).filename().string() + ":" + std::to_string(errorLine);
                if (ImGui::SmallButton(jumpLabel.c_str()))
                {
                    CDesktopIntegration::OpenFileInCodeEditor(errorFile, errorLine);
                }
                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip("%s (%s:%d)", lang.Word("open_in_editor"), errorFile.c_str(), errorLine);
                }
                ImGui::SameLine();
            }
            ImGui::PushStyleColor(ImGuiCol_Text, color);
            if (ImGui::Selectable(lineText.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick))
            {
                if (hasErrorLoc && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                {
                    CDesktopIntegration::OpenFileInCodeEditor(errorFile, errorLine);
                }
                else
                {
                    ImGui::SetClipboardText(entry.m_Message.c_str());
                    SetStatusMessage(lang.Word("copied_to_clipboard"));
                }
            }
            ImGui::PopStyleColor();
            ImGui::PopID();
        }

        if (m_ConsoleAutoScroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
        {
            ImGui::SetScrollHereY(1.0f);
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

void CEditor::DrawProfilerWindow()
{
    if (!m_ShowProfiler)
    {
        return;
    }

    if (ImGui::Begin(lang.Word("profiler"), &m_ShowProfiler))
    {
        ImGui::Text("FPS: %.1f   |   %s: %.2f ms", m_LastProfilerStats.m_Fps, lang.Word("frame_time_ms"),
                    m_LastProfilerStats.m_FrameTimeMs);
        ImGui::Text("%s: %d   |   %s: %d   |   %s: %d (%s: %d, %s: %d)", lang.Word("draw_calls"),
                    m_LastProfilerStats.m_DrawCalls, lang.Word("triangles"), m_LastProfilerStats.m_TriangleCount,
                    lang.Word("entities"), m_LastProfilerStats.m_EntityCount, lang.Word("meshes"),
                    m_LastProfilerStats.m_VisibleMeshCount, lang.Word("lights"),
                    m_LastProfilerStats.m_ActiveLightCount);

        const int totalCandidateMeshes = m_LastProfilerStats.m_VisibleMeshCount + m_LastProfilerStats.m_CulledMeshCount;
        const float culledPct = totalCandidateMeshes > 0
            ? (100.0f * static_cast<float>(m_LastProfilerStats.m_CulledMeshCount) /
               static_cast<float>(totalCandidateMeshes))
            : 0.0f;
        if (ImGui::Checkbox(lang.Word("frustum_culling"), &m_Preferences.m_FrustumCullingEnabled))
        {
            RequestSceneRedraw();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("|  %s: %d / %d (%.0f%%)  |  %s: %d", lang.Word("culled_meshes"),
                            m_LastProfilerStats.m_CulledMeshCount, totalCandidateMeshes, culledPct,
                            lang.Word("culled_triangles"), m_LastProfilerStats.m_CulledTriangleCount);

        ImGui::Spacing();
        ImGui::PlotLines(lang.Word("fps_history"), m_aProfilerFpsHistory.data(),
                         static_cast<int>(m_aProfilerFpsHistory.size()), m_ProfilerHistoryCursor,
                         TextFormat("%.1f FPS", m_LastProfilerStats.m_Fps), 0.0f, 240.0f, ImVec2(0.0f, 60.0f));
        ImGui::PlotLines(lang.Word("frame_time_ms"), m_aProfilerFrameTimeHistory.data(),
                         static_cast<int>(m_aProfilerFrameTimeHistory.size()), m_ProfilerHistoryCursor,
                         TextFormat("%.2f ms", m_LastProfilerStats.m_FrameTimeMs), 0.0f, 50.0f, ImVec2(0.0f, 60.0f));
        ImGui::PlotLines(lang.Word("draw_calls"), m_aProfilerDrawCallHistory.data(),
                         static_cast<int>(m_aProfilerDrawCallHistory.size()), m_ProfilerHistoryCursor,
                         TextFormat("%d", m_LastProfilerStats.m_DrawCalls), 0.0f, 500.0f, ImVec2(0.0f, 50.0f));

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextUnformatted(lang.Word("memory_and_gpu"));
        ImGui::Text("%s: %s   |   %s: %s", lang.Word("renderer_backend"),
                    m_LastProfilerStats.m_BackendName.empty() ? "-" : m_LastProfilerStats.m_BackendName.c_str(),
                    lang.Word("gpu_adapter"),
                    m_LastProfilerStats.m_GpuName.empty() ? "-" : m_LastProfilerStats.m_GpuName.c_str());
        ImGui::Text("%s: %.1f MB   |   %s: %.1f MB   |   %s: %.1f MB", lang.Word("process_ram"),
                    m_LastProfilerStats.m_RamUsedMb, lang.Word("peak_ram"), m_LastProfilerStats.m_RamPeakMb,
                    lang.Word("private_memory"), m_LastProfilerStats.m_RamPrivateMb);
        if (m_LastProfilerStats.m_VramBudgetMb > 0.0f)
        {
            ImGui::Text("%s: %.1f / %.0f MB (%.1f%%)", lang.Word("gpu_vram"), m_LastProfilerStats.m_VramUsedMb,
                        m_LastProfilerStats.m_VramBudgetMb,
                        (m_LastProfilerStats.m_VramUsedMb / m_LastProfilerStats.m_VramBudgetMb) * 100.0f);
        }

        const float ramScaleMax = std::max(256.0f, m_LastProfilerStats.m_RamPeakMb * 1.25f);
        ImGui::PlotLines(lang.Word("ram_history_mb"), m_aProfilerRamHistory.data(),
                         static_cast<int>(m_aProfilerRamHistory.size()), m_ProfilerHistoryCursor,
                         TextFormat("%.1f MB", m_LastProfilerStats.m_RamUsedMb), 0.0f, ramScaleMax,
                         ImVec2(0.0f, 50.0f));
        if (m_LastProfilerStats.m_VramBudgetMb > 0.0f)
        {
            const float vramScaleMax = std::max(256.0f, m_LastProfilerStats.m_VramUsedMb * 1.5f);
            ImGui::PlotLines(lang.Word("vram_history_mb"), m_aProfilerVramHistory.data(),
                             static_cast<int>(m_aProfilerVramHistory.size()), m_ProfilerHistoryCursor,
                             TextFormat("%.1f MB", m_LastProfilerStats.m_VramUsedMb), 0.0f, vramScaleMax,
                             ImVec2(0.0f, 50.0f));
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextUnformatted(lang.Word("cpu_stage_timings"));
        if (ImGui::BeginTable("ProfilerTimingsTable", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg))
        {
            ImGui::TableSetupColumn(lang.Word("stage"));
            ImGui::TableSetupColumn(lang.Word("time_ms"));
            ImGui::TableHeadersRow();

            auto addTimingRow = [](const char* pName, float ms)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(pName);
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%.3f ms", ms);
            };

            addTimingRow(lang.Word("stage_update_frame"), m_LastProfilerStats.m_UpdateFrameMs);
            addTimingRow(lang.Word("stage_scene_renderer_update"), m_LastProfilerStats.m_SceneRendererUpdateMs);
            addTimingRow(lang.Word("stage_shadow_pass"), m_LastProfilerStats.m_ShadowPassMs);
            addTimingRow(lang.Word("stage_main_3d_pass"), m_LastProfilerStats.m_Main3dPassMs);
            addTimingRow(lang.Word("stage_imgui_editor_pass"), m_LastProfilerStats.m_ImguiEditorMs);
            addTimingRow(lang.Word("stage_gpu_present"), m_LastProfilerStats.m_EndDrawingMs);
            addTimingRow(lang.Word("stage_hierarchy_panel"), m_UiTimings.m_HierarchyMs);
            addTimingRow(lang.Word("stage_inspector_panel"), m_UiTimings.m_InspectorMs);
            addTimingRow(lang.Word("stage_scene_game_viewport"), m_UiTimings.m_ScenePanelMs);
            addTimingRow(lang.Word("stage_asset_browser"), m_UiTimings.m_AssetsMs);
            ImGui::EndTable();
        }

        ImGui::Spacing();
        ImGui::Separator();
        const std::vector<SThreadUsageSnapshot> vThreadUsage = m_CpuTaskPool.GetThreadUsageSnapshot();
        ImGui::Text(lang.Word("ctaskpool_threads_n_tracked_threads"), vThreadUsage.size());
        for (const SThreadUsageSnapshot& info : vThreadUsage)
        {
            const float fraction = std::clamp(info.m_UtilizationPercent / 100.0f, 0.0f, 1.0f);
            const std::string overlay = TextFormat("%s: %.1f%% (%s)", info.m_Name.c_str(), info.m_UtilizationPercent,
                                                   info.m_CurrentTask.c_str());
            ImGui::ProgressBar(fraction, ImVec2(-1.0f, 18.0f), overlay.c_str());
        }
    }
    ImGui::End();
}
