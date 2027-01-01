#include "editor/editor_game_view.h"

#include "editor.h"
#include "editor/editor_preferences.h"
#include "editor/editor_state.h"
#include "editor/editor_toolbar_widgets.h"
#include "engine/canvas_system.h"
#include "engine/scene_camera.h"
#include "language_manager.h"
#include "project.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#define lang CLanguageManager::Get()

namespace
{
    constexpr float SCALE_SLIDER_WIDTH = 90.0f;
    constexpr float MIN_SCALE_SLIDER_WIDTH = 40.0f;
    constexpr float SCALE_VALUE_WIDTH = 40.0f;
    constexpr float WHEEL_ZOOM_STEP = 1.1f;
    constexpr float OPTION_SPACING = 2.0f;
    constexpr float STATISTICS_MARGIN = 8.0f;
    constexpr float STATISTICS_PADDING = 10.0f;
    constexpr float RGBA_BYTES = 4.0f;
    constexpr float BYTES_IN_MEGABYTE = 1024.0f * 1024.0f;

    enum class EGameViewSize
    {
        FREE,
        ASPECT,
        RESOLUTION,
        BUILD_WINDOW
    };

    struct SGameViewAspect
    {
        const char* m_pLabel = nullptr;
        float m_Width = 0.0f;
        float m_Height = 0.0f;
        EGameViewSize m_Kind = EGameViewSize::FREE;
    };

    struct SToolbarOption
    {
        const char* m_pId = nullptr;
        const char* m_pLabel = nullptr;
        bool* m_pValue = nullptr;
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

    SGameViewAspect ResolveAspect(int index, const SProjectBuildSettings& buildSettings)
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

    std::string AspectLabel(const SGameViewAspect& aspect)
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

    std::string DisplayLabel(int display)
    {
        return std::string(lang.Word("display")) + " " + std::to_string(display + 1);
    }

    ImVec2 FitAspect(const ImVec2& available, const SGameViewAspect& aspect)
    {
        if (aspect.m_Width <= 0.0f || aspect.m_Height <= 0.0f)
        {
            return ImVec2(std::floor(available.x), std::floor(available.y));
        }
        const float ratio = aspect.m_Width / aspect.m_Height;
        if (available.x / available.y > ratio)
        {
            return ImVec2(std::floor(available.y * ratio), std::floor(available.y));
        }
        return ImVec2(std::floor(available.x), std::floor(available.x / ratio));
    }

    float OptionsWidth(const std::array<SToolbarOption, 4>& aOptions)
    {
        float width = CToolbarWidgets::LabelButtonWidth(lang.Word("gizmos"), false) +
            CToolbarWidgets::ArrowButtonWidth() + CToolbarWidgets::GROUP_SPACING;
        for (const SToolbarOption& option : aOptions)
        {
            width += CToolbarWidgets::LabelButtonWidth(option.m_pLabel, false) + OPTION_SPACING;
        }
        return width;
    }

    bool DrawGizmoItems(CPreferences& preferences)
    {
        bool changed = ImGui::Checkbox(lang.Word("gizmos"), &preferences.m_GameGizmos);
        ImGui::Separator();
        ImGui::BeginDisabled(!preferences.m_GameGizmos);
        changed |= ImGui::Checkbox(lang.Word("debug_draw"), &preferences.m_GameDebugDraw);
        changed |= ImGui::Checkbox(lang.Word("show_collision_shapes"), &preferences.m_GameColliders);
        ImGui::EndDisabled();
        return changed;
    }

    std::string FormatCount(std::uint64_t count)
    {
        if (count < 1000)
        {
            return std::to_string(count);
        }
        const bool millions = count >= 1000000;
        return TextFormat(millions ? "%.2fM" : "%.1fk", static_cast<double>(count) / (millions ? 1000000.0 : 1000.0));
    }
} // anonymous

void CGameView::SetScale(float scale)
{
    m_Scale = std::clamp(scale, m_Layout.m_MinScale, MAX_SCALE);
    m_FitScale = m_Scale <= m_Layout.m_MinScale;
}

SGameViewLayout CGameView::ComputeLayout(const ImVec2& available, int aspectIndex,
                                         const SProjectBuildSettings& buildSettings) const
{
    SGameViewLayout layout;
    if (available.x < 1.0f || available.y < 1.0f)
    {
        return layout;
    }
    const SGameViewAspect aspect = ResolveAspect(aspectIndex, buildSettings);
    const bool fixedResolution =
        aspect.m_Kind == EGameViewSize::RESOLUTION || aspect.m_Kind == EGameViewSize::BUILD_WINDOW;
    const ImVec2 fitted = FitAspect(available, aspect);
    layout.m_RenderSize = fixedResolution ? ImVec2(aspect.m_Width, aspect.m_Height)
                                          : ImVec2(std::max(fitted.x, 1.0f), std::max(fitted.y, 1.0f));
    if (fixedResolution)
    {
        layout.m_MinScale =
            std::min({ 1.0f, available.x / layout.m_RenderSize.x, available.y / layout.m_RenderSize.y });
    }
    layout.m_Scale = m_FitScale ? layout.m_MinScale : std::clamp(m_Scale, layout.m_MinScale, MAX_SCALE);
    layout.m_ImageSize = ImVec2(std::max(1.0f, std::floor(layout.m_RenderSize.x * layout.m_Scale)),
                                std::max(1.0f, std::floor(layout.m_RenderSize.y * layout.m_Scale)));
    return layout;
}

ImVec4 CGameView::GetVisibleRect(const CViewportState& viewport) const
{
    const float left = std::max(viewport.m_WindowPos.x, m_VisiblePos.x);
    const float top = std::max(viewport.m_WindowPos.y, m_VisiblePos.y);
    const float right = std::min(viewport.m_WindowPos.x + viewport.m_WindowSize.x, m_VisiblePos.x + m_VisibleSize.x);
    const float bottom = std::min(viewport.m_WindowPos.y + viewport.m_WindowSize.y, m_VisiblePos.y + m_VisibleSize.y);
    return ImVec4(left, top, std::max(0.0f, right - left), std::max(0.0f, bottom - top));
}

void CGameView::Draw(CEditor& editor)
{
    DrawToolbar(editor);
    DrawImage(editor);
}

void CGameView::DrawToolbar(CEditor& editor)
{
    const SToolbarArea area = CToolbarWidgets::Begin();
    DrawDisplayMenu();
    CToolbarWidgets::GroupSeparator();
    DrawAspectMenu(editor);
    CToolbarWidgets::GroupSeparator();
    DrawScaleSlider();
    if (DrawOptions(editor.m_Preferences, area.m_Origin.x + area.m_Width))
    {
        editor.m_Preferences.Save();
    }
    CToolbarWidgets::End(area);
}

void CGameView::DrawDisplayMenu()
{
    const float anchorX = ImGui::GetCursorScreenPos().x;
    if (CToolbarWidgets::LabelButton("##game_display", DisplayLabel(m_Display).c_str(), true))
    {
        ImGui::OpenPopup("##game_display_popup");
    }
    if (!CToolbarWidgets::BeginDropdown("##game_display_popup", anchorX))
    {
        return;
    }
    for (int display = 0; display < quark::DISPLAY_COUNT; ++display)
    {
        if (ImGui::MenuItem(DisplayLabel(display).c_str(), nullptr, display == m_Display))
        {
            m_Display = display;
        }
    }
    CToolbarWidgets::EndDropdown();
}

void CGameView::DrawAspectMenu(CEditor& editor)
{
    CPreferences& preferences = editor.m_Preferences;
    const float anchorX = ImGui::GetCursorScreenPos().x;
    const std::string currentLabel = AspectLabel(ResolveAspect(preferences.m_GameViewAspect, editor.m_BuildSettings));
    if (CToolbarWidgets::LabelButton("##game_aspect", currentLabel.c_str(), true))
    {
        ImGui::OpenPopup("##game_aspect_popup");
    }
    if (!CToolbarWidgets::BeginDropdown("##game_aspect_popup", anchorX))
    {
        return;
    }
    constexpr int FIRST_RESOLUTION = static_cast<int>(GAME_VIEW_ASPECTS.size()) - 3;
    for (int i = 0; i < static_cast<int>(GAME_VIEW_ASPECTS.size()); ++i)
    {
        if (i == FIRST_RESOLUTION)
        {
            ImGui::Separator();
        }
        const bool selected = i == preferences.m_GameViewAspect;
        const std::string label = AspectLabel(ResolveAspect(i, editor.m_BuildSettings));
        if (ImGui::MenuItem(label.c_str(), nullptr, selected) && !selected)
        {
            preferences.m_GameViewAspect = i;
            preferences.Save();
            m_FitScale = true;
        }
    }
    CToolbarWidgets::EndDropdown();
}

void CGameView::DrawScaleSlider()
{
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(lang.Word("scale"));
    ImGui::SameLine(0.0f, CToolbarWidgets::GROUP_SPACING);

    const float remaining = ImGui::GetContentRegionAvail().x - SCALE_VALUE_WIDTH - CToolbarWidgets::GROUP_SPACING;
    float scale = m_Layout.m_Scale;
    ImGui::SetNextItemWidth(std::clamp(remaining, MIN_SCALE_SLIDER_WIDTH, SCALE_SLIDER_WIDTH));
    if (ImGui::SliderFloat("##game_scale", &scale, m_Layout.m_MinScale, MAX_SCALE, "", ImGuiSliderFlags_NoInput))
    {
        const bool resetHeld = ImGui::GetIO().MouseClickedLastCount[ImGuiMouseButton_Left] > 1;
        SetScale(resetHeld ? 1.0f : scale);
        m_ScaleFromCenter = true;
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        SetScale(1.0f);
        m_ScaleFromCenter = true;
    }
    ImGui::SameLine(0.0f, CToolbarWidgets::GROUP_SPACING);
    const float valueX = ImGui::GetCursorScreenPos().x;
    ImGui::Text("%.2gx", static_cast<double>(m_Layout.m_Scale));
    ImGui::SameLine();
    ImGui::SetCursorScreenPos(ImVec2(valueX + SCALE_VALUE_WIDTH, ImGui::GetCursorScreenPos().y));
}

bool CGameView::DrawOptions(CPreferences& preferences, float rightEdge)
{
    const std::array<SToolbarOption, 4> aOptions = {
        { { "##game_maximize", lang.Word("maximize_on_play"), &preferences.m_GameMaximizeOnPlay },
          { "##game_mute", lang.Word("mute_audio"), &preferences.m_GameMuteAudio },
          { "##game_touch", lang.Word("simulate_touch"), &preferences.m_GameSimulateTouch },
          { "##game_stats", lang.Word("stats"), &preferences.m_GameStats } }
    };
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    const float optionsX = rightEdge - OptionsWidth(aOptions);
    bool changed = false;
    if (optionsX < cursor.x)
    {
        const float menuWidth = CToolbarWidgets::LabelButtonWidth("...", false) + CToolbarWidgets::GROUP_SPACING;
        ImGui::SetCursorScreenPos(ImVec2(std::max(cursor.x, rightEdge - menuWidth), cursor.y));
        const float anchorX = ImGui::GetCursorScreenPos().x;
        if (CToolbarWidgets::LabelButton("##game_options", "...", false))
        {
            ImGui::OpenPopup("##game_options_popup");
        }
        if (CToolbarWidgets::BeginDropdown("##game_options_popup", anchorX))
        {
            for (const SToolbarOption& option : aOptions)
            {
                changed |= ImGui::Checkbox(option.m_pLabel, option.m_pValue);
            }
            ImGui::Separator();
            changed |= DrawGizmoItems(preferences);
            CToolbarWidgets::EndDropdown();
        }
        return changed;
    }

    ImGui::SetCursorScreenPos(ImVec2(optionsX, cursor.y));
    for (const SToolbarOption& option : aOptions)
    {
        if (CToolbarWidgets::LabelToggle(option.m_pId, option.m_pLabel, *option.m_pValue))
        {
            *option.m_pValue = !*option.m_pValue;
            changed = true;
        }
        ImGui::SameLine(0.0f, OPTION_SPACING);
    }
    const float gizmosX = ImGui::GetCursorScreenPos().x;
    if (CToolbarWidgets::LabelToggle("##game_gizmos", lang.Word("gizmos"), preferences.m_GameGizmos))
    {
        preferences.m_GameGizmos = !preferences.m_GameGizmos;
        changed = true;
    }
    if (CToolbarWidgets::ArrowButton("##game_gizmos_more"))
    {
        ImGui::OpenPopup("##game_gizmos_popup");
    }
    if (CToolbarWidgets::BeginDropdown("##game_gizmos_popup", gizmosX))
    {
        changed |= DrawGizmoItems(preferences);
        CToolbarWidgets::EndDropdown();
    }
    return changed;
}

ImVec2 CGameView::UpdateNavigation(const CEditor& editor, const ImVec2& available)
{
    const CViewportState& viewport = editor.m_Ui.m_GameViewport;
    const ImGuiIO& io = ImGui::GetIO();
    const int aspectIndex = editor.m_Preferences.m_GameViewAspect;
    const bool allowed = !editor.m_IsPlaying || editor.m_IsPaused;
    m_Panning = allowed && ImGui::IsMouseDown(ImGuiMouseButton_Middle) &&
        (m_Panning || (m_Hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)));
    ImVec2 scroll = m_Scroll;
    if (m_Panning)
    {
        scroll.x -= io.MouseDelta.x;
        scroll.y -= io.MouseDelta.y;
    }
    m_Layout = ComputeLayout(available, aspectIndex, editor.m_BuildSettings);
    const bool wheelZoom = allowed && m_Hovered && io.MouseWheel != 0.0f;
    const bool scaleFromCenter = m_ScaleFromCenter && !wheelZoom;
    m_ScaleFromCenter = false;
    if ((!wheelZoom && !scaleFromCenter) || viewport.m_WindowSize.x <= 0.0f || viewport.m_WindowSize.y <= 0.0f)
    {
        return scroll;
    }
    const ImVec2 pivot = scaleFromCenter
        ? ImVec2(m_VisiblePos.x + available.x * 0.5f, m_VisiblePos.y + available.y * 0.5f)
        : io.MousePos;
    const float anchorX = (pivot.x - viewport.m_WindowPos.x) / viewport.m_WindowSize.x;
    const float anchorY = (pivot.y - viewport.m_WindowPos.y) / viewport.m_WindowSize.y;
    if (wheelZoom)
    {
        SetScale(m_Layout.m_Scale * std::pow(WHEEL_ZOOM_STEP, io.MouseWheel));
        m_Layout = ComputeLayout(available, aspectIndex, editor.m_BuildSettings);
    }
    scroll.x = anchorX * m_Layout.m_ImageSize.x - (pivot.x - m_VisiblePos.x);
    scroll.y = anchorY * m_Layout.m_ImageSize.y - (pivot.y - m_VisiblePos.y);
    return scroll;
}

void CGameView::DrawImage(CEditor& editor)
{
    CViewportState& viewport = editor.m_Ui.m_GameViewport;
    const ImVec2 available = ImGui::GetContentRegionAvail();
    if (available.x < 1.0f || available.y < 1.0f)
    {
        return;
    }
    const ImVec2 scroll = UpdateNavigation(editor, available);
    if (scroll.x != m_Scroll.x || scroll.y != m_Scroll.y)
    {
        ImGui::SetNextWindowScroll(ImVec2(std::max(scroll.x, 0.0f), std::max(scroll.y, 0.0f)));
    }
    ImGui::SetNextWindowContentSize(m_Layout.m_ImageSize);
    ImGuiWindowFlags flags = ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (m_Hovered)
    {
        flags |= ImGuiWindowFlags_NoMove;
    }
    if (editor.m_IsPlaying)
    {
        flags |= ImGuiWindowFlags_NoNavInputs;
    }
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_ScrollbarBg));
    ImGui::BeginChild("##game_image", available, ImGuiChildFlags_None, flags);
    ImGui::PopStyleColor();

    const ImVec2 windowSize = ImGui::GetWindowSize();
    const float scrollbarSize = ImGui::GetStyle().ScrollbarSize;
    m_VisiblePos = ImGui::GetWindowPos();
    m_VisibleSize = ImVec2(windowSize.x - (ImGui::GetScrollMaxY() > 0.0f ? scrollbarSize : 0.0f),
                           windowSize.y - (ImGui::GetScrollMaxX() > 0.0f ? scrollbarSize : 0.0f));
    m_Scroll = ImVec2(ImGui::GetScrollX(), ImGui::GetScrollY());
    ImGui::GetWindowDrawList()->AddRectFilled(
        m_VisiblePos, ImVec2(m_VisiblePos.x + m_VisibleSize.x, m_VisiblePos.y + m_VisibleSize.y),
        IM_COL32(16, 17, 20, 255));

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    viewport.m_RenderSize = m_Layout.m_RenderSize;
    viewport.m_WindowSize = m_Layout.m_ImageSize;
    viewport.m_WindowPos =
        ImVec2(origin.x + std::max(0.0f, std::floor((m_VisibleSize.x - m_Layout.m_ImageSize.x) * 0.5f)),
               origin.y + std::max(0.0f, std::floor((m_VisibleSize.y - m_Layout.m_ImageSize.y) * 0.5f)));
    viewport.DrawImage(m_Layout.m_Scale > 1.0f);

    if (!editor.m_GameCameraAvailable && !quark::ui::CCanvasSystem::HasCanvasOnDisplay(editor.m_Scene, m_Display))
    {
        DrawMissingCamera(editor);
    }
    if (editor.m_Preferences.m_GameStats)
    {
        DrawStatistics(editor);
    }

    const ImVec4 visible = GetVisibleRect(viewport);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool mouseInside = mouse.x >= visible.x && mouse.x <= visible.x + visible.z && mouse.y >= visible.y &&
        mouse.y <= visible.y + visible.w;
    const bool anyPopupOpen = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    viewport.m_Hovered = mouseInside && ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() && !anyPopupOpen;
    m_Hovered = viewport.m_Hovered;
    ImGui::EndChild();
    viewport.m_Focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
}

void CGameView::DrawMissingCamera(const CEditor& editor) const
{
    ImDrawList* pDrawList = ImGui::GetWindowDrawList();
    const ImVec2 visibleMax(m_VisiblePos.x + m_VisibleSize.x, m_VisiblePos.y + m_VisibleSize.y);
    pDrawList->AddRectFilled(m_VisiblePos, visibleMax, IM_COL32(0, 0, 0, 255));

    std::array<std::string, 2> aLines = { lang.Word("no_cameras_found"), ":(" };
    if (quark::CSceneCamera::FindMain(editor.m_Scene) >= 0)
    {
        aLines = { DisplayLabel(m_Display), lang.Word("no_cameras_found") };
    }
    const float fontSize = ImGui::GetFontSize() * 2.5f;
    float y = m_VisiblePos.y + (m_VisibleSize.y - fontSize * static_cast<float>(aLines.size())) * 0.5f;
    for (const std::string& line : aLines)
    {
        const ImVec2 size = ImGui::GetFont()->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, line.c_str());
        pDrawList->AddText(ImGui::GetFont(), fontSize, ImVec2(m_VisiblePos.x + (m_VisibleSize.x - size.x) * 0.5f, y),
                           IM_COL32(230, 230, 230, 255), line.c_str());
        y += size.y;
    }
}

void CGameView::DrawStatistics(const CEditor& editor) const
{
    const float frameMs = GetFrameTime() * 1000.0f;
    const ImVec2& renderSize = m_Layout.m_RenderSize;
    const auto fnLine = [](const char* pKey, const std::string& value)
    {
        return std::string(lang.Word(pKey)) + ": " + value;
    };
    const std::vector<std::string> vLines = {
        lang.Word("statistics"),
        TextFormat("%.1f FPS (%.1f ms)", frameMs > 0.0f ? 1000.0 / static_cast<double>(frameMs) : 0.0,
                   static_cast<double>(frameMs)),
        fnLine("draw_calls", FormatCount(m_Stats.m_DrawCalls)),
        fnLine("saved_by_batching", std::to_string(m_Stats.m_SavedByBatching)),
        fnLine("vertex_count", FormatCount(m_Stats.m_Vertices)),
        fnLine("meshes", std::to_string(m_Stats.m_VisibleMeshCount)),
        fnLine("culled_meshes", std::to_string(m_Stats.m_CulledMeshCount)),
        fnLine("lights", std::to_string(m_Stats.m_LightCount)),
        fnLine("entities", std::to_string(editor.m_Scene.m_vEntities.size())),
        fnLine("screen",
               TextFormat("%dx%d - %.1f MB", static_cast<int>(renderSize.x), static_cast<int>(renderSize.y),
                          static_cast<double>(renderSize.x * renderSize.y * RGBA_BYTES / BYTES_IN_MEGABYTE))),
    };
    float width = 0.0f;
    for (const std::string& line : vLines)
    {
        width = std::max(width, ImGui::CalcTextSize(line.c_str()).x);
    }
    const float lineHeight = ImGui::GetTextLineHeightWithSpacing();
    const ImVec2 max(m_VisiblePos.x + m_VisibleSize.x - STATISTICS_MARGIN,
                     m_VisiblePos.y + STATISTICS_MARGIN + STATISTICS_PADDING * 2.0f +
                         lineHeight * static_cast<float>(vLines.size()));
    const ImVec2 min(max.x - width - STATISTICS_PADDING * 2.0f, m_VisiblePos.y + STATISTICS_MARGIN);
    ImDrawList* pDrawList = ImGui::GetWindowDrawList();
    pDrawList->AddRectFilled(min, max, ImGui::GetColorU32(ImGuiCol_PopupBg, 0.88f), 4.0f);
    pDrawList->AddRect(min, max, ImGui::GetColorU32(ImGuiCol_Border), 4.0f);
    for (size_t i = 0; i < vLines.size(); ++i)
    {
        pDrawList->AddText(
            ImVec2(min.x + STATISTICS_PADDING, min.y + STATISTICS_PADDING + lineHeight * static_cast<float>(i)),
            ImGui::GetColorU32(ImGuiCol_Text, i == 0 ? 1.0f : 0.85f), vLines[i].c_str());
    }
}
