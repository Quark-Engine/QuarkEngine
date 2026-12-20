#include "editor/editor_components_ui.h"

#include "editor/editor_component_widgets.h"
#include "imgui.h"
#include "entity.h"
#include "editor/editor.h"
#include "language_manager.h"
#include "engine/canvas_system.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

#define lang CLanguageManager::Get()

using namespace component_widgets;

namespace
{
    struct SAnchorPresetAxis
    {
        const char* m_pName;
        float m_Min;
        float m_Max;
    };

    const SAnchorPresetAxis A_HORIZONTAL_PRESETS[] = {
        { "left", 0.0f, 0.0f }, { "center", 0.5f, 0.5f }, { "right", 1.0f, 1.0f }, { "stretch", 0.0f, 1.0f }
    };

    const SAnchorPresetAxis A_VERTICAL_PRESETS[] = {
        { "top", 1.0f, 1.0f }, { "middle", 0.5f, 0.5f }, { "bottom", 0.0f, 0.0f }, { "stretch", 0.0f, 1.0f }
    };

    int FindAnchorPreset(const SAnchorPresetAxis* aPresets, float anchorMin, float anchorMax)
    {
        for (int i = 0; i < 4; ++i)
        {
            if (std::abs(aPresets[i].m_Min - anchorMin) < 0.0001f && std::abs(aPresets[i].m_Max - anchorMax) < 0.0001f)
            {
                return i;
            }
        }
        return -1;
    }

    void DrawAnchorPresetIcon(ImDrawList* pDrawList, const ImVec2& min, const ImVec2& max, int horizontal, int vertical,
                              bool highlighted)
    {
        const ImU32 frameColor = highlighted ? IM_COL32(220, 220, 220, 255) : IM_COL32(150, 150, 150, 255);
        const ImU32 anchorColor = IM_COL32(230, 80, 80, 255);
        const ImU32 rectColor = IM_COL32(200, 200, 200, 255);
        const float inset = (max.x - min.x) * 0.22f;
        const ImVec2 frameMin(min.x + inset, min.y + inset);
        const ImVec2 frameMax(max.x - inset, max.y - inset);
        if (horizontal < 0 || vertical < 0)
        {
            pDrawList->AddRect(frameMin, frameMax, frameColor);
            pDrawList->AddLine(frameMin, frameMax, frameColor);
            return;
        }
        pDrawList->AddRect(frameMin, frameMax, frameColor);
        const float width = frameMax.x - frameMin.x;
        const float height = frameMax.y - frameMin.y;
        const SAnchorPresetAxis& horizontalAxis = A_HORIZONTAL_PRESETS[horizontal];
        const SAnchorPresetAxis& verticalAxis = A_VERTICAL_PRESETS[vertical];
        const float left = frameMin.x + width * horizontalAxis.m_Min;
        const float right = frameMin.x + width * horizontalAxis.m_Max;
        const float top = frameMin.y + height * (1.0f - verticalAxis.m_Max);
        const float bottom = frameMin.y + height * (1.0f - verticalAxis.m_Min);
        const float half = width * 0.18f;
        const ImVec2 innerMin(horizontal == 3 ? left + 2.0f : left - half, vertical == 3 ? top + 2.0f : top - half);
        const ImVec2 innerMax(horizontal == 3 ? right - 2.0f : right + half,
                              vertical == 3 ? bottom - 2.0f : bottom + half);
        pDrawList->AddRectFilled(innerMin, innerMax, rectColor);
        if (horizontal == 3)
        {
            pDrawList->AddLine(ImVec2(left, (top + bottom) * 0.5f), ImVec2(right, (top + bottom) * 0.5f), anchorColor,
                               1.5f);
        }
        if (vertical == 3)
        {
            pDrawList->AddLine(ImVec2((left + right) * 0.5f, top), ImVec2((left + right) * 0.5f, bottom), anchorColor,
                               1.5f);
        }
        if (horizontal != 3 && vertical != 3)
        {
            pDrawList->AddCircleFilled(ImVec2(left, top), 2.0f, anchorColor);
        }
    }

    Vec2 ResolveParentSize(const CScene& scene, int entityIndex)
    {
        quark::ui::CCanvasSystem& canvasSystem = quark::ui::CCanvasSystem::Get();
        const int canvasIndex = canvasSystem.FindCanvasForEntity(scene, entityIndex);
        const Vec2 canvasSize = canvasSystem.ResolveCanvasSize(scene, canvasIndex, { 0.0f, 0.0f });
        const int parentIndex = scene.FindEntityIndexById(scene.m_vEntities[entityIndex].m_ParentId);
        if (parentIndex < 0 || parentIndex == canvasIndex ||
            !scene.m_vEntities[parentIndex].GetRectTransformComponent())
        {
            return canvasSize;
        }
        const Rectangle parentRect = canvasSystem.ComputeElementCanvasRect(scene, parentIndex, canvasSize);
        return { parentRect.width, parentRect.height };
    }

    void ApplyAnchorPreset(CUiRectTransformComponent& rectTransform, int axis, const SAnchorPresetAxis& preset,
                           const Vec2& parentSize, bool setPivot, bool setPosition)
    {
        const Rectangle before = rectTransform.CalculateLocalRect(parentSize);
        const float parentLength = axis == 0 ? parentSize.x : parentSize.y;
        const float start = axis == 0 ? before.x : before.y;
        const float length = axis == 0 ? before.width : before.height;
        float& anchorMin = axis == 0 ? rectTransform.m_AnchorMin.x : rectTransform.m_AnchorMin.y;
        float& anchorMax = axis == 0 ? rectTransform.m_AnchorMax.x : rectTransform.m_AnchorMax.y;
        float& pivot = axis == 0 ? rectTransform.m_Pivot.x : rectTransform.m_Pivot.y;
        float& sizeDelta = axis == 0 ? rectTransform.m_Size.x : rectTransform.m_Size.y;
        float& anchoredPosition = axis == 0 ? rectTransform.m_AnchoredPosition.x : rectTransform.m_AnchoredPosition.y;
        anchorMin = preset.m_Min;
        anchorMax = preset.m_Max;
        if (setPivot)
        {
            pivot = preset.m_Min == preset.m_Max ? preset.m_Min : 0.5f;
        }
        const float anchorSpan = parentLength * (anchorMax - anchorMin);
        if (setPosition)
        {
            sizeDelta = anchorMin != anchorMax ? 0.0f : length;
            anchoredPosition = 0.0f;
            return;
        }
        sizeDelta = length - anchorSpan;
        anchoredPosition = start + length * pivot - (anchorMin * parentLength + anchorSpan * pivot);
    }

    bool DrawAnchorPresetButton(CEditor& editor, CUiRectTransformComponent& rectTransform, const Vec2& parentSize)
    {
        const int horizontal =
            FindAnchorPreset(A_HORIZONTAL_PRESETS, rectTransform.m_AnchorMin.x, rectTransform.m_AnchorMax.x);
        const int vertical =
            FindAnchorPreset(A_VERTICAL_PRESETS, rectTransform.m_AnchorMin.y, rectTransform.m_AnchorMax.y);
        const float buttonSize = ImGui::GetFrameHeight() * 2.0f + ImGui::GetStyle().ItemSpacing.y;
        const ImVec2 buttonMin = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##AnchorPresetButton", ImVec2(buttonSize, buttonSize)))
        {
            ImGui::OpenPopup("##AnchorPresetsPopup");
        }
        const ImVec2 buttonMax(buttonMin.x + buttonSize, buttonMin.y + buttonSize);
        ImDrawList* pDrawList = ImGui::GetWindowDrawList();
        pDrawList->AddRectFilled(buttonMin, buttonMax,
                                 ImGui::GetColorU32(ImGui::IsItemHovered() ? ImGuiCol_ButtonHovered : ImGuiCol_Button),
                                 3.0f);
        DrawAnchorPresetIcon(pDrawList, buttonMin, buttonMax, horizontal, vertical, ImGui::IsItemHovered());
        const auto drawAxisCaption = [&](const char* pCaption, const ImVec2& position)
        {
            pDrawList->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.75f, position,
                               ImGui::GetColorU32(ImGuiCol_TextDisabled), pCaption);
        };
        drawAxisCaption(horizontal >= 0 ? A_HORIZONTAL_PRESETS[horizontal].m_pName : "custom",
                        ImVec2(buttonMin.x + 2.0f, buttonMin.y - ImGui::GetFontSize() * 0.75f));

        bool changed = false;
        if (ImGui::BeginPopup("##AnchorPresetsPopup"))
        {
            const ImGuiIO& io = ImGui::GetIO();
            ImGui::TextUnformatted(lang.Word("anchor_presets"));
            ImGui::TextDisabled("%s", lang.Word("shift_also_set_pivot_alt_also_set_positi"));
            ImGui::Separator();
            const float cellSize = 44.0f;
            const float captionWidth = 52.0f;
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            ImDrawList* pPopupDrawList = ImGui::GetWindowDrawList();
            const ImU32 captionColor = ImGui::GetColorU32(ImGuiCol_TextDisabled);
            for (int column = 0; column < 4; ++column)
            {
                pPopupDrawList->AddText(ImVec2(origin.x + captionWidth + column * cellSize + 4.0f, origin.y),
                                        captionColor, A_HORIZONTAL_PRESETS[column].m_pName);
            }
            const float gridTop = origin.y + ImGui::GetTextLineHeightWithSpacing();
            for (int row = 0; row < 4; ++row)
            {
                pPopupDrawList->AddText(ImVec2(origin.x, gridTop + row * cellSize + cellSize * 0.35f), captionColor,
                                        A_VERTICAL_PRESETS[row].m_pName);
                for (int column = 0; column < 4; ++column)
                {
                    const ImVec2 cellMin(origin.x + captionWidth + column * cellSize, gridTop + row * cellSize);
                    ImGui::SetCursorScreenPos(cellMin);
                    ImGui::PushID(row * 4 + column);
                    const bool clicked = ImGui::InvisibleButton("##preset", ImVec2(cellSize - 4.0f, cellSize - 4.0f));
                    const bool hovered = ImGui::IsItemHovered();
                    ImGui::PopID();
                    const ImVec2 cellMax(cellMin.x + cellSize - 4.0f, cellMin.y + cellSize - 4.0f);
                    const bool current = row == vertical && column == horizontal;
                    pPopupDrawList->AddRectFilled(cellMin, cellMax,
                                                  ImGui::GetColorU32(hovered       ? ImGuiCol_ButtonHovered
                                                                         : current ? ImGuiCol_ButtonActive
                                                                                   : ImGuiCol_FrameBg),
                                                  3.0f);
                    DrawAnchorPresetIcon(pPopupDrawList, cellMin, cellMax, column, row, hovered || current);
                    if (clicked)
                    {
                        editor.SaveState();
                        ApplyAnchorPreset(rectTransform, 0, A_HORIZONTAL_PRESETS[column], parentSize, io.KeyShift,
                                          io.KeyAlt);
                        ApplyAnchorPreset(rectTransform, 1, A_VERTICAL_PRESETS[row], parentSize, io.KeyShift,
                                          io.KeyAlt);
                        changed = true;
                        ImGui::CloseCurrentPopup();
                    }
                }
            }
            ImGui::SetCursorScreenPos(ImVec2(origin.x, gridTop + cellSize * 4.0f));
            ImGui::Dummy(ImVec2(captionWidth + cellSize * 4.0f, 0.0f));
            ImGui::EndPopup();
        }
        return changed;
    }

    bool DrawLabeledFloatColumn(CEditor& editor, const char* pLabel, float& value, float width)
    {
        ImGui::BeginGroup();
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", pLabel);
        ImGui::SetNextItemWidth(width);
        ImGui::PushID(pLabel);
        float edited = value;
        const bool changed = ImGui::DragFloat("##value", &edited, 0.5f, 0.0f, 0.0f, "%g");
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
        ImGui::PopID();
        ImGui::EndGroup();
        if (changed)
        {
            value = edited;
        }
        return changed;
    }

    void DrawRectTransformFields(CEditor& editor, CEntity& entity, CUiRectTransformComponent* pRectTransform)
    {
        const int entityIndex = static_cast<int>(&entity - editor.m_Scene.m_vEntities.data());
        const Vec2 parentSize = ResolveParentSize(editor.m_Scene, entityIndex);
        bool changed = false;

        const bool stretchX = pRectTransform->m_AnchorMin.x != pRectTransform->m_AnchorMax.x;
        const bool stretchY = pRectTransform->m_AnchorMin.y != pRectTransform->m_AnchorMax.y;
        ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.75f));
        changed |= DrawAnchorPresetButton(editor, *pRectTransform, parentSize);
        ImGui::SameLine();
        const float columnWidth = -FLT_MIN;
        if (!ImGui::BeginTable("##RectFields", 3, ImGuiTableFlags_SizingStretchSame))
        {
            return;
        }
        Vec2 offsetMin = pRectTransform->GetOffsetMin();
        Vec2 offsetMax = pRectTransform->GetOffsetMax();
        ImGui::TableNextColumn();
        if (stretchX)
        {
            float left = offsetMin.x;
            if (DrawLabeledFloatColumn(editor, lang.Word("left"), left, columnWidth))
            {
                pRectTransform->SetOffsetMin({ left, offsetMin.y });
                changed = true;
            }
        }
        else
        {
            float positionX = pRectTransform->m_AnchoredPosition.x;
            if (DrawLabeledFloatColumn(editor, lang.Word("pos_x"), positionX, columnWidth))
            {
                pRectTransform->m_AnchoredPosition.x = positionX;
                changed = true;
            }
        }
        offsetMin = pRectTransform->GetOffsetMin();
        offsetMax = pRectTransform->GetOffsetMax();
        ImGui::TableNextColumn();
        if (stretchY)
        {
            float top = -offsetMax.y;
            if (DrawLabeledFloatColumn(editor, lang.Word("top"), top, columnWidth))
            {
                pRectTransform->SetOffsetMax({ offsetMax.x, -top });
                changed = true;
            }
        }
        else
        {
            float positionY = pRectTransform->m_AnchoredPosition.y;
            if (DrawLabeledFloatColumn(editor, lang.Word("pos_y"), positionY, columnWidth))
            {
                pRectTransform->m_AnchoredPosition.y = positionY;
                changed = true;
            }
        }
        ImGui::TableNextColumn();
        changed |= DrawLabeledFloatColumn(editor, lang.Word("pos_z"), pRectTransform->m_PositionZ, columnWidth);
        offsetMin = pRectTransform->GetOffsetMin();
        offsetMax = pRectTransform->GetOffsetMax();
        ImGui::TableNextColumn();
        if (stretchX)
        {
            float right = -offsetMax.x;
            if (DrawLabeledFloatColumn(editor, lang.Word("right"), right, columnWidth))
            {
                pRectTransform->SetOffsetMax({ -right, offsetMax.y });
                changed = true;
            }
        }
        else
        {
            float width = pRectTransform->m_Size.x;
            if (DrawLabeledFloatColumn(editor, lang.Word("width"), width, columnWidth))
            {
                pRectTransform->m_Size.x = width;
                changed = true;
            }
        }
        offsetMin = pRectTransform->GetOffsetMin();
        ImGui::TableNextColumn();
        if (stretchY)
        {
            float bottom = offsetMin.y;
            if (DrawLabeledFloatColumn(editor, lang.Word("bottom"), bottom, columnWidth))
            {
                pRectTransform->SetOffsetMin({ offsetMin.x, bottom });
                changed = true;
            }
        }
        else
        {
            float height = pRectTransform->m_Size.y;
            if (DrawLabeledFloatColumn(editor, lang.Word("height"), height, columnWidth))
            {
                pRectTransform->m_Size.y = height;
                changed = true;
            }
        }
        ImGui::EndTable();

        SPropertyGrid grid{ &editor, &entity };
        if (ImGui::TreeNodeEx(lang.Word("anchors"), ImGuiTreeNodeFlags_SpanAvailWidth))
        {
            if (BeginPropertyGrid("##RectAnchors"))
            {
                Vec2 anchorMin = pRectTransform->m_AnchorMin;
                Vec2 anchorMax = pRectTransform->m_AnchorMax;
                const bool minChanged = PropertyVec2(grid, lang.Word("min"), anchorMin, 0.01f);
                const bool maxChanged = PropertyVec2(grid, lang.Word("max"), anchorMax, 0.01f);
                if (minChanged || maxChanged)
                {
                    ApplyAnchorPreset(*pRectTransform, 0,
                                      { "", std::clamp(anchorMin.x, 0.0f, 1.0f), std::clamp(anchorMax.x, 0.0f, 1.0f) },
                                      parentSize, false, false);
                    ApplyAnchorPreset(*pRectTransform, 1,
                                      { "", std::clamp(anchorMin.y, 0.0f, 1.0f), std::clamp(anchorMax.y, 0.0f, 1.0f) },
                                      parentSize, false, false);
                }
                ImGui::EndTable();
            }
            ImGui::TreePop();
        }
        if (BeginPropertyGrid("##RectProperties"))
        {
            Vec2 pivot = pRectTransform->m_Pivot;
            if (PropertyVec2(grid, lang.Word("pivot"), pivot, 0.01f))
            {
                const Rectangle before = pRectTransform->CalculateLocalRect(parentSize);
                pRectTransform->m_Pivot = pivot;
                const Rectangle after = pRectTransform->CalculateLocalRect(parentSize);
                pRectTransform->m_AnchoredPosition.x += before.x - after.x;
                pRectTransform->m_AnchoredPosition.y += before.y - after.y;
            }
            PropertySpacer();
            Vec3 rotation = { pRectTransform->m_RotationX, pRectTransform->m_RotationY, pRectTransform->m_Rotation2D };
            if (PropertyVec3(grid, lang.Word("rotation"), rotation, 0.5f))
            {
                pRectTransform->m_RotationX = rotation.x;
                pRectTransform->m_RotationY = rotation.y;
                pRectTransform->m_Rotation2D = rotation.z;
            }
            Vec3 scale = { pRectTransform->m_Scale2D.x, pRectTransform->m_Scale2D.y, pRectTransform->m_ScaleZ };
            if (PropertyVec3(grid, lang.Word("scale"), scale, 0.01f))
            {
                pRectTransform->m_Scale2D = { scale.x, scale.y };
                pRectTransform->m_ScaleZ = scale.z;
            }
            ImGui::EndTable();
        }
        if (changed || grid.m_Changed)
        {
            editor.m_SceneDirty = true;
        }
    }
} // anonymous

void CComponentUIHelper::DrawUiRectTransformComponent(CEditor& editor, CEntity& entity,
                                                      CUiRectTransformComponent* pRectTransform)
{
    if (!pRectTransform)
    {
        return;
    }
    const CCanvasComponent* pCanvas = entity.GetCanvasComponent();
    const bool drivenByCanvas = pCanvas && pCanvas->m_RenderMode != ECanvasRenderMode::WORLD_SPACE;
    if (drivenByCanvas)
    {
        ImGui::TextDisabled("%s", lang.Word("some_values_driven_by_canvas"));
        ImGui::BeginDisabled();
    }
    DrawRectTransformFields(editor, entity, pRectTransform);
    if (drivenByCanvas)
    {
        ImGui::EndDisabled();
    }
}
