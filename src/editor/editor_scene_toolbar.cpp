#include "editor/editor_scene_toolbar.h"
#include "camera.h"
#include "editor/editor.h"
#include "editor/editor_theme.h"
#include "imgui.h"
#include "language_manager.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cmath>

#define lang CLanguageManager::Get()

namespace
{
    constexpr float TOOLBAR_HEIGHT = 30.0f;
    constexpr float BUTTON_HEIGHT = 22.0f;
    constexpr float ICON_BUTTON_WIDTH = 28.0f;
    constexpr float ARROW_BUTTON_WIDTH = 14.0f;
    constexpr float GROUP_SPACING = 6.0f;
    constexpr float POPUP_ITEM_WIDTH = 150.0f;
    constexpr float PI_F = 3.14159265f;

    enum class EToolbarIcon
    {
        GLOBAL,
        LOCAL,
        PIVOT,
        CENTER,
        SNAP,
        GRID,
        SHADED,
        WIREFRAME,
        EFFECTS,
        CAMERA,
    };

    ImU32 ContentColor()
    {
        return ImGui::GetColorU32(ImGuiCol_Text);
    }

    ImVec2 ItemCenter()
    {
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        return ImVec2(std::floor((min.x + max.x) * 0.5f) + 0.5f, std::floor((min.y + max.y) * 0.5f) + 0.5f);
    }

    void Tooltip(const char* pText)
    {
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort))
        {
            ImGui::SetTooltip("%s", pText);
        }
    }

    void StrokeEllipse(ImDrawList* pDraw, const ImVec2& center, float radiusX, float radiusY, ImU32 color,
                       float thickness)
    {
        constexpr int SEGMENTS = 24;
        pDraw->PathClear();
        for (int i = 0; i < SEGMENTS; ++i)
        {
            const float angle = 2.0f * PI_F * static_cast<float>(i) / static_cast<float>(SEGMENTS);
            pDraw->PathLineTo(ImVec2(center.x + std::cos(angle) * radiusX, center.y + std::sin(angle) * radiusY));
        }
        pDraw->PathStroke(color, thickness, ImDrawFlags_Closed);
    }

    void DrawDownArrow(ImDrawList* pDraw, const ImVec2& center, ImU32 color)
    {
        pDraw->AddTriangleFilled(ImVec2(center.x - 3.5f, center.y - 1.5f), ImVec2(center.x + 3.5f, center.y - 1.5f),
                                 ImVec2(center.x, center.y + 2.5f), color);
    }

    void DrawIcon(ImDrawList* pDraw, EToolbarIcon icon, const ImVec2& c, ImU32 color)
    {
        switch (icon)
        {
            case EToolbarIcon::GLOBAL:
            {
                pDraw->AddCircle(c, 6.5f, color, 24, 1.3f);
                StrokeEllipse(pDraw, c, 2.8f, 6.5f, color, 1.2f);
                pDraw->AddLine(ImVec2(c.x - 6.5f, c.y), ImVec2(c.x + 6.5f, c.y), color, 1.2f);
                break;
            }
            case EToolbarIcon::LOCAL:
            {
                const ImVec2 aHex[6] = {
                    ImVec2(c.x, c.y - 7.0f), ImVec2(c.x + 6.0f, c.y - 3.5f), ImVec2(c.x + 6.0f, c.y + 3.5f),
                    ImVec2(c.x, c.y + 7.0f), ImVec2(c.x - 6.0f, c.y + 3.5f), ImVec2(c.x - 6.0f, c.y - 3.5f),
                };
                pDraw->AddPolyline(aHex, 6, color, 1.3f, ImDrawFlags_Closed);
                pDraw->AddLine(c, ImVec2(c.x - 6.0f, c.y - 3.5f), color, 1.2f);
                pDraw->AddLine(c, ImVec2(c.x + 6.0f, c.y - 3.5f), color, 1.2f);
                pDraw->AddLine(c, ImVec2(c.x, c.y + 7.0f), color, 1.2f);
                break;
            }
            case EToolbarIcon::PIVOT:
            case EToolbarIcon::CENTER:
            {
                pDraw->AddRect(ImVec2(c.x - 6.0f, c.y - 6.0f), ImVec2(c.x + 6.0f, c.y + 6.0f), color, 1.5f, 1.2f);
                const ImVec2 dot = icon == EToolbarIcon::CENTER ? c : ImVec2(c.x - 6.0f, c.y + 6.0f);
                pDraw->AddCircleFilled(dot, 2.8f, color, 12);
                break;
            }
            case EToolbarIcon::SNAP:
            {
                const ImVec2 arcCenter(c.x, c.y + 0.5f);
                pDraw->PathClear();
                pDraw->PathArcTo(arcCenter, 4.5f, 0.0f, PI_F, 12);
                pDraw->PathStroke(color, 2.6f);
                pDraw->AddLine(ImVec2(c.x - 4.5f, arcCenter.y), ImVec2(c.x - 4.5f, c.y - 3.0f), color, 2.6f);
                pDraw->AddLine(ImVec2(c.x + 4.5f, arcCenter.y), ImVec2(c.x + 4.5f, c.y - 3.0f), color, 2.6f);
                pDraw->AddRectFilled(ImVec2(c.x - 5.8f, c.y - 7.0f), ImVec2(c.x - 3.2f, c.y - 4.5f), color);
                pDraw->AddRectFilled(ImVec2(c.x + 3.2f, c.y - 7.0f), ImVec2(c.x + 5.8f, c.y - 4.5f), color);
                break;
            }
            case EToolbarIcon::GRID:
            {
                for (float offset : { -2.5f, 2.5f })
                {
                    pDraw->AddLine(ImVec2(c.x + offset, c.y - 7.0f), ImVec2(c.x + offset, c.y + 7.0f), color, 1.3f);
                    pDraw->AddLine(ImVec2(c.x - 7.0f, c.y + offset), ImVec2(c.x + 7.0f, c.y + offset), color, 1.3f);
                }
                break;
            }
            case EToolbarIcon::SHADED:
            {
                pDraw->AddCircleFilled(c, 6.5f, color, 24);
                break;
            }
            case EToolbarIcon::WIREFRAME:
            {
                pDraw->AddCircle(c, 6.5f, color, 24, 1.3f);
                StrokeEllipse(pDraw, c, 6.5f, 2.5f, color, 1.1f);
                StrokeEllipse(pDraw, c, 2.5f, 6.5f, color, 1.1f);
                break;
            }
            case EToolbarIcon::EFFECTS:
            {
                pDraw->AddCircleFilled(c, 3.0f, color, 16);
                for (int i = 0; i < 8; ++i)
                {
                    const float angle = PI_F * 0.25f * static_cast<float>(i);
                    const ImVec2 dir(std::cos(angle), std::sin(angle));
                    pDraw->AddLine(ImVec2(c.x + dir.x * 5.0f, c.y + dir.y * 5.0f),
                                   ImVec2(c.x + dir.x * 7.5f, c.y + dir.y * 7.5f), color, 1.4f);
                }
                break;
            }
            case EToolbarIcon::CAMERA:
            {
                pDraw->AddRectFilled(ImVec2(c.x - 7.0f, c.y - 4.0f), ImVec2(c.x + 2.0f, c.y + 4.0f), color, 1.5f);
                pDraw->AddTriangleFilled(ImVec2(c.x + 2.0f, c.y), ImVec2(c.x + 7.0f, c.y - 4.0f),
                                         ImVec2(c.x + 7.0f, c.y + 4.0f), color);
                break;
            }
        }
    }

    bool IconToggle(const char* pId, EToolbarIcon icon, bool active, const char* pTooltip)
    {
        if (active)
        {
            CThemeManager::PushAccentButton();
        }
        const bool clicked = ImGui::Button(pId, ImVec2(ICON_BUTTON_WIDTH, BUTTON_HEIGHT));
        DrawIcon(ImGui::GetWindowDrawList(), icon, ItemCenter(), ContentColor());
        if (active)
        {
            CThemeManager::PopVariant();
        }
        Tooltip(pTooltip);
        return clicked;
    }

    bool ArrowButton(const char* pId)
    {
        ImGui::SameLine(0.0f, 1.0f);
        const bool clicked = ImGui::Button(pId, ImVec2(ARROW_BUTTON_WIDTH, BUTTON_HEIGHT));
        DrawDownArrow(ImGui::GetWindowDrawList(), ItemCenter(), ContentColor());
        return clicked;
    }

    bool LabelButton(const char* pId, const char* pLabel, bool dropdown, bool hasIcon, EToolbarIcon icon)
    {
        const float iconWidth = hasIcon ? 20.0f : 0.0f;
        const float arrowWidth = dropdown ? 14.0f : 0.0f;
        const float textWidth = ImGui::CalcTextSize(pLabel).x;
        const float width = std::round(8.0f + iconWidth + textWidth + arrowWidth + 8.0f);
        const bool clicked = ImGui::Button(pId, ImVec2(width, BUTTON_HEIGHT));

        const ImVec2 min = ImGui::GetItemRectMin();
        const float midY = std::floor(min.y + BUTTON_HEIGHT * 0.5f) + 0.5f;
        ImDrawList* pDraw = ImGui::GetWindowDrawList();
        const ImU32 color = ContentColor();
        if (hasIcon)
        {
            DrawIcon(pDraw, icon, ImVec2(min.x + 8.0f + 8.0f, midY), color);
        }
        const float textY = std::floor(min.y + (BUTTON_HEIGHT - ImGui::GetFontSize()) * 0.5f);
        pDraw->AddText(ImVec2(min.x + 8.0f + iconWidth, textY), color, pLabel);
        if (dropdown)
        {
            DrawDownArrow(pDraw, ImVec2(min.x + width - 8.0f - 5.0f, midY), color);
        }
        return clicked;
    }

    float LabelButtonWidth(const char* pLabel, bool dropdown, bool hasIcon)
    {
        return std::round(16.0f + (hasIcon ? 20.0f : 0.0f) + ImGui::CalcTextSize(pLabel).x + (dropdown ? 14.0f : 0.0f));
    }

    void GroupSeparator()
    {
        ImGui::SameLine(0.0f, GROUP_SPACING);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddLine(ImVec2(pos.x, pos.y + 4.0f), ImVec2(pos.x, pos.y + BUTTON_HEIGHT - 4.0f),
                                            ImGui::GetColorU32(ImGuiCol_Separator), 1.0f);
        ImGui::Dummy(ImVec2(1.0f, BUTTON_HEIGHT));
        ImGui::SameLine(0.0f, GROUP_SPACING);
    }

    bool BeginDropdown(const char* pId, float anchorX)
    {
        ImGui::SetNextWindowPos(ImVec2(anchorX, ImGui::GetItemRectMax().y + 3.0f));
        if (!ImGui::BeginPopup(pId))
        {
            return false;
        }
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 6.0f));
        return true;
    }

    void EndDropdown()
    {
        ImGui::PopStyleVar();
        ImGui::EndPopup();
    }

    bool Slider(const char* pLabel, float& value, float min, float max, const char* pFormat, bool& outSave)
    {
        ImGui::SetNextItemWidth(POPUP_ITEM_WIDTH);
        const bool changed = ImGui::SliderFloat(pLabel, &value, min, max, pFormat);
        outSave |= ImGui::IsItemDeactivatedAfterEdit();
        return changed;
    }
} // anonymous

void CSceneToolbar::Draw(CEditor& editor, CFlyCamera& camera)
{
    CPreferences& prefs = editor.m_Preferences;
    bool save = false;

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    pDraw->AddRectFilled(origin, ImVec2(origin.x + width, origin.y + TOOLBAR_HEIGHT),
                         ImGui::GetColorU32(ImGuiCol_MenuBarBg));
    pDraw->AddLine(ImVec2(origin.x, origin.y + TOOLBAR_HEIGHT - 0.5f),
                   ImVec2(origin.x + width, origin.y + TOOLBAR_HEIGHT - 0.5f), ImGui::GetColorU32(ImGuiCol_Border));

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 4.0f);
    ImGui::SetCursorScreenPos(ImVec2(origin.x + 6.0f, origin.y + (TOOLBAR_HEIGHT - BUTTON_HEIGHT) * 0.5f));

    const bool pivotCenter = prefs.m_GizmoPivotCenter;
    if (LabelButton("##scene_pivot", pivotCenter ? lang.Word("center") : lang.Word("pivot"), false, true,
                    pivotCenter ? EToolbarIcon::CENTER : EToolbarIcon::PIVOT))
    {
        prefs.m_GizmoPivotCenter = !prefs.m_GizmoPivotCenter;
        save = true;
    }

    ImGui::SameLine();
    const bool localSpace = prefs.m_GizmoLocalSpace;
    if (LabelButton("##scene_space", localSpace ? lang.Word("local") : lang.Word("global"), false, true,
                    localSpace ? EToolbarIcon::LOCAL : EToolbarIcon::GLOBAL))
    {
        prefs.m_GizmoLocalSpace = !prefs.m_GizmoLocalSpace;
        save = true;
    }

    GroupSeparator();

    const float snapX = ImGui::GetCursorScreenPos().x;
    if (IconToggle("##scene_snap", EToolbarIcon::SNAP, prefs.m_GizmoSnapEnabled, lang.Word("enable_gizmo_snapping")))
    {
        prefs.m_GizmoSnapEnabled = !prefs.m_GizmoSnapEnabled;
        save = true;
    }
    if (ArrowButton("##scene_snap_more"))
    {
        ImGui::OpenPopup("##scene_snap_popup");
    }
    if (BeginDropdown("##scene_snap_popup", snapX))
    {
        save |= ImGui::Checkbox(lang.Word("enable_gizmo_snapping"), &prefs.m_GizmoSnapEnabled);
        Slider(lang.Word("translation_snap"), prefs.m_GizmoTranslationSnap, 0.01f, 10.0f, "%.2f", save);
        Slider(lang.Word("rotation_snap"), prefs.m_GizmoRotationSnap, 1.0f, 90.0f, "%.1f deg", save);
        Slider(lang.Word("scale_snap"), prefs.m_GizmoScaleSnap, 0.01f, 1.0f, "%.2f", save);
        EndDropdown();
    }

    ImGui::SameLine(0.0f, 4.0f);
    const float gridX = ImGui::GetCursorScreenPos().x;
    if (IconToggle("##scene_grid", EToolbarIcon::GRID, prefs.m_ShowGrid, lang.Word("show_scene_grid")))
    {
        prefs.m_ShowGrid = !prefs.m_ShowGrid;
        save = true;
    }
    if (ArrowButton("##scene_grid_more"))
    {
        ImGui::OpenPopup("##scene_grid_popup");
    }
    if (BeginDropdown("##scene_grid_popup", gridX))
    {
        save |= ImGui::Checkbox(lang.Word("show_scene_grid"), &prefs.m_ShowGrid);
        save |= ImGui::Checkbox(lang.Word("show_coordinate_axes"), &prefs.m_ShowAxes);
        EndDropdown();
    }

    GroupSeparator();

    if (IconToggle("##scene_shaded", EToolbarIcon::SHADED, !prefs.m_WireframeEnabled, lang.Word("shaded")))
    {
        prefs.m_WireframeEnabled = false;
        save = true;
    }
    ImGui::SameLine(0.0f, 1.0f);
    if (IconToggle("##scene_wireframe", EToolbarIcon::WIREFRAME, prefs.m_WireframeEnabled, lang.Word("wireframe")))
    {
        prefs.m_WireframeEnabled = true;
        save = true;
    }

    ImGui::SameLine(0.0f, 4.0f);
    const float effectsX = ImGui::GetCursorScreenPos().x;
    if (IconToggle("##scene_effects", EToolbarIcon::EFFECTS, prefs.m_SkyboxEnabled, lang.Word("procedural_skybox")))
    {
        prefs.m_SkyboxEnabled = !prefs.m_SkyboxEnabled;
        save = true;
    }
    if (ArrowButton("##scene_effects_more"))
    {
        ImGui::OpenPopup("##scene_effects_popup");
    }
    if (BeginDropdown("##scene_effects_popup", effectsX))
    {
        save |= ImGui::Checkbox(lang.Word("procedural_skybox"), &prefs.m_SkyboxEnabled);
        save |= ImGui::Checkbox(lang.Word("enable_shadows"), &prefs.m_ShadowsEnabled);
        save |= ImGui::Checkbox(lang.Word("aces_tone_mapping"), &prefs.m_ToneMappingEnabled);
        EndDropdown();
    }

    GroupSeparator();

    const float gizmosX = ImGui::GetCursorScreenPos().x;
    if (LabelButton("##scene_gizmos", lang.Word("gizmos"), true, false, EToolbarIcon::GRID))
    {
        ImGui::OpenPopup("##scene_gizmos_popup");
    }
    if (BeginDropdown("##scene_gizmos_popup", gizmosX))
    {
        save |= ImGui::Checkbox(lang.Word("show_selection_visualization"), &prefs.m_ShowSelectionVisualization);
        save |= ImGui::Checkbox(lang.Word("show_collision_shapes"), &prefs.m_ShowColliders);
        save |= ImGui::Checkbox(lang.Word("show_bounding_boxes"), &prefs.m_ShowBoundingBoxes);
        save |= ImGui::Checkbox(lang.Word("show_light_helpers"), &prefs.m_ShowLightHelpers);
        save |= ImGui::Checkbox(lang.Word("show_camera_frustum"), &prefs.m_ShowCameras);
        EndDropdown();
    }

    ImGui::SameLine(0.0f, 4.0f);
    const float layersX = ImGui::GetCursorScreenPos().x;
    if (LabelButton("##scene_layers", lang.Word("layers"), true, false, EToolbarIcon::GRID))
    {
        ImGui::OpenPopup("##scene_layers_popup");
    }
    if (BeginDropdown("##scene_layers_popup", layersX))
    {
        if (ImGui::Selectable(lang.Word("everything"), prefs.m_SceneVisibleLayers == 0xFFFFFFFFu,
                              ImGuiSelectableFlags_NoAutoClosePopups))
        {
            prefs.m_SceneVisibleLayers = 0xFFFFFFFFu;
            save = true;
        }
        if (ImGui::Selectable(lang.Word("nothing"), prefs.m_SceneVisibleLayers == 0u,
                              ImGuiSelectableFlags_NoAutoClosePopups))
        {
            prefs.m_SceneVisibleLayers = 0u;
            save = true;
        }
        ImGui::Separator();
        const quark::physics::SPhysicsLayerSettings& layers = quark::script::CScriptEngine::Get().GetPhysicsLayers();
        for (int layer = 0; layer < quark::physics::LAYER_COUNT; ++layer)
        {
            const std::string& layerName = layers.m_aNames[static_cast<size_t>(layer)];
            if (layerName.empty())
            {
                continue;
            }
            const std::uint32_t bit = 1u << layer;
            bool visible = (prefs.m_SceneVisibleLayers & bit) != 0;
            ImGui::PushID(layer);
            if (ImGui::Checkbox(layerName.c_str(), &visible))
            {
                prefs.m_SceneVisibleLayers =
                    visible ? (prefs.m_SceneVisibleLayers | bit) : (prefs.m_SceneVisibleLayers & ~bit);
                save = true;
            }
            ImGui::PopID();
        }
        EndDropdown();
    }

    const float twoDWidth = 32.0f;
    const float cameraWidth = LabelButtonWidth("", true, true);
    const float rightGroupWidth = twoDWidth + 4.0f + cameraWidth + 6.0f;
    const float rightX = origin.x + width - rightGroupWidth;
    ImGui::SameLine(0.0f, GROUP_SPACING);
    if (rightX > ImGui::GetCursorScreenPos().x)
    {
        ImGui::SetCursorScreenPos(ImVec2(rightX, ImGui::GetCursorScreenPos().y));
    }

    ImGui::BeginDisabled(editor.m_IsPlaying);
    const bool twoD = editor.m_Scene2DMode;
    if (twoD)
    {
        CThemeManager::PushAccentButton();
    }
    if (ImGui::Button("2D", ImVec2(twoDWidth, BUTTON_HEIGHT)))
    {
        editor.SetScene2DMode(camera, !editor.m_Scene2DMode);
    }
    if (twoD)
    {
        CThemeManager::PopVariant();
    }
    ImGui::EndDisabled();

    ImGui::SameLine(0.0f, 4.0f);
    const float cameraX = ImGui::GetCursorScreenPos().x;
    if (LabelButton("##scene_camera", "", true, true, EToolbarIcon::CAMERA))
    {
        ImGui::OpenPopup("##scene_camera_popup");
    }
    Tooltip(lang.Word("camera"));
    if (BeginDropdown("##scene_camera_popup", std::min(cameraX, origin.x + width - 280.0f)))
    {
        Slider(lang.Word("camera_speed"), prefs.m_CameraSpeed, 0.1f, 20.0f, "%.1f", save);
        ImGui::BeginDisabled(editor.m_Scene2DMode);
        if (Slider(lang.Word("camera_fov"), prefs.m_CameraFov, 20.0f, 120.0f, "%.0f deg", save))
        {
            camera.m_Cam.fovy = prefs.m_CameraFov;
        }
        ImGui::EndDisabled();
        save |= ImGui::Checkbox(lang.Word("orbit_camera_controls"), &prefs.m_OrbitCamera);
        EndDropdown();
    }

    ImGui::PopStyleVar(4);
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(width, TOOLBAR_HEIGHT));

    if (save)
    {
        prefs.Save();
    }
}
