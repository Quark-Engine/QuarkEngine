#include "editor/editor_components_ui.h"

#include "editor/editor_component_widgets.h"
#include "imgui.h"
#include "entity.h"
#include "editor/editor.h"
#include "language_manager.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <string>

#define lang CLanguageManager::Get()

using namespace component_widgets;

namespace
{
    bool PropertyBoolPair(SPropertyGrid& grid, const char* pLabel, bool& first, bool& second, int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        bool editedFirst = first;
        bool editedSecond = second;
        bool changed = ImGui::Checkbox(lang.Word("width"), &editedFirst);
        ImGui::SameLine();
        changed |= ImGui::Checkbox(lang.Word("height"), &editedSecond);
        ImGui::PopID();
        if (changed)
        {
            grid.m_pEditor->SaveState();
            first = editedFirst;
            second = editedSecond;
            grid.m_Changed = true;
        }
        return changed;
    }

    const char* const A_CHILD_ALIGNMENT_KEYS[] = { "upper_left",  "upper_center",  "upper_right",
                                                   "middle_left", "middle_center", "middle_right",
                                                   "lower_left",  "lower_center",  "lower_right" };

    bool DrawPaddingRows(SPropertyGrid& grid, SUiLayoutPadding& padding)
    {
        PropertyLabel(lang.Word("slice_padding"), 0);
        bool changed = false;
        changed |= PropertyFloat(grid, lang.Word("left"), padding.m_Left, 1.0f, 0.0f, 0.0f, 1);
        changed |= PropertyFloat(grid, lang.Word("right"), padding.m_Right, 1.0f, 0.0f, 0.0f, 1);
        changed |= PropertyFloat(grid, lang.Word("top"), padding.m_Top, 1.0f, 0.0f, 0.0f, 1);
        changed |= PropertyFloat(grid, lang.Word("bottom"), padding.m_Bottom, 1.0f, 0.0f, 0.0f, 1);
        return changed;
    }

    void AssignSelfTargetGraphic(CEntity& entity, SUiSelectable& selectable)
    {
        if (selectable.m_TargetGraphicId < 0 && entity.GetImageComponent())
        {
            selectable.m_TargetGraphicId = entity.m_Id;
        }
    }

    template <typename TLayout>
    void DrawLinearLayoutProperties(CEditor& editor, CEntity& entity, TLayout& layout, const char* pTableId)
    {
        if (!BeginPropertyGrid(pTableId))
        {
            return;
        }
        SPropertyGrid grid{ &editor, &entity };
        DrawPaddingRows(grid, layout.m_Padding);
        PropertyFloat(grid, lang.Word("spacing"), layout.m_Spacing, 0.5f, 0.0f, 0.0f);
        PropertyEnum(grid, lang.Word("child_alignment"), layout.m_ChildAlignment,
                     TranslatedNames(A_CHILD_ALIGNMENT_KEYS).data(), IM_ARRAYSIZE(A_CHILD_ALIGNMENT_KEYS));
        PropertyCheckbox(grid, lang.Word("reverse_arrangement"), layout.m_ReverseArrangement);
        PropertyBoolPair(grid, lang.Word("control_child_size"), layout.m_ChildControlWidth,
                         layout.m_ChildControlHeight);
        PropertyBoolPair(grid, lang.Word("use_child_scale"), layout.m_ChildScaleWidth, layout.m_ChildScaleHeight);
        PropertyBoolPair(grid, lang.Word("child_force_expand"), layout.m_ChildForceExpandWidth,
                         layout.m_ChildForceExpandHeight);
        ImGui::EndTable();
        if (grid.m_Changed)
        {
            editor.m_SceneDirty = true;
        }
    }
} // anonymous

void CComponentUIHelper::DrawHorizontalLayoutComponent(CEditor& editor, CEntity& entity,
                                                       CHorizontalLayoutComponent* pLayout)
{
    if (pLayout)
    {
        DrawLinearLayoutProperties(editor, entity, *pLayout, "##HorizontalLayout");
    }
}

void CComponentUIHelper::DrawVerticalLayoutComponent(CEditor& editor, CEntity& entity,
                                                     CVerticalLayoutComponent* pLayout)
{
    if (pLayout)
    {
        DrawLinearLayoutProperties(editor, entity, *pLayout, "##VerticalLayout");
    }
}

void CComponentUIHelper::DrawGridLayoutComponent(CEditor& editor, CEntity& entity, CGridLayoutComponent* pLayout)
{
    if (!pLayout || !BeginPropertyGrid("##GridLayout"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    DrawPaddingRows(grid, pLayout->m_Padding);
    PropertyVec2(grid, lang.Word("cell_size"), pLayout->m_CellSize, 0.5f);
    PropertyVec2(grid, lang.Word("spacing"), pLayout->m_Spacing, 0.5f);
    const char* const apCorners[] = { lang.Word("upper_left"), lang.Word("upper_right"), lang.Word("lower_left"),
                                      lang.Word("lower_right") };
    PropertyEnum(grid, lang.Word("start_corner"), pLayout->m_StartCorner, apCorners, IM_ARRAYSIZE(apCorners));
    const char* const apAxes[] = { lang.Word("horizontal"), lang.Word("vertical") };
    PropertyEnum(grid, lang.Word("start_axis"), pLayout->m_StartAxis, apAxes, IM_ARRAYSIZE(apAxes));
    PropertyEnum(grid, lang.Word("child_alignment"), pLayout->m_ChildAlignment,
                 TranslatedNames(A_CHILD_ALIGNMENT_KEYS).data(), IM_ARRAYSIZE(A_CHILD_ALIGNMENT_KEYS));
    const char* const apConstraints[] = { lang.Word("flexible"), lang.Word("fixed_column_count"),
                                          lang.Word("fixed_row_count") };
    PropertyEnum(grid, lang.Word("constraint"), pLayout->m_Constraint, apConstraints, IM_ARRAYSIZE(apConstraints));
    if (pLayout->m_Constraint != EUiGridConstraint::FLEXIBLE)
    {
        PropertyInt(grid, lang.Word("constraint_count"), pLayout->m_ConstraintCount, 1, 10000, 1);
    }
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawCanvasGroupComponent(CEditor& editor, CEntity& entity, CCanvasGroupComponent* pGroup)
{
    if (!pGroup || !BeginPropertyGrid("##CanvasGroup"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertySlider(grid, lang.Word("alpha"), pGroup->m_Alpha, 0.0f, 1.0f);
    PropertyCheckbox(grid, lang.Word("interactable"), pGroup->m_Interactable);
    PropertyCheckbox(grid, lang.Word("blocks_raycasts"), pGroup->m_BlocksRaycasts);
    PropertyCheckbox(grid, lang.Word("ignore_parent_groups"), pGroup->m_IgnoreParentGroups);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawMaskComponent(CEditor& editor, CEntity& entity, CMaskComponent* pMask)
{
    if (!pMask || !BeginPropertyGrid("##Mask"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyCheckbox(grid, lang.Word("show_mask_graphic"), pMask->m_ShowMaskGraphic);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawRectMask2DComponent(CEditor& editor, CEntity& entity, CRectMask2DComponent* pRectMask)
{
    if (!pRectMask || !BeginPropertyGrid("##RectMask2D"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyLabel(lang.Word("slice_padding"), 0);
    ImGui::PushID("Padding");
    float aPadding[4] = { pRectMask->m_aPadding[0], pRectMask->m_aPadding[1], pRectMask->m_aPadding[2],
                          pRectMask->m_aPadding[3] };
    if (ImGui::DragFloat4("##padding", aPadding, 0.5f, 0.0f, 0.0f, "%g"))
    {
        std::copy(std::begin(aPadding), std::end(aPadding), pRectMask->m_aPadding.begin());
        grid.m_Changed = true;
    }
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("%s", lang.Word("left_bottom_right_top"));
    }
    TrackActivation(grid);
    ImGui::PopID();
    PropertyLabel(lang.Word("softness"), 0);
    ImGui::PushID("Softness");
    int aSoftness[2] = { pRectMask->m_aSoftness[0], pRectMask->m_aSoftness[1] };
    if (ImGui::DragInt2("##softness", aSoftness, 0.25f, 0, 10000))
    {
        pRectMask->m_aSoftness[0] = std::max(0, aSoftness[0]);
        pRectMask->m_aSoftness[1] = std::max(0, aSoftness[1]);
        grid.m_Changed = true;
    }
    TrackActivation(grid);
    ImGui::PopID();
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawAspectRatioFitterComponent(CEditor& editor, CEntity& entity,
                                                        CAspectRatioFitterComponent* pFitter)
{
    if (!pFitter || !BeginPropertyGrid("##AspectRatioFitter"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const char* const apModes[] = { lang.Word("none"), lang.Word("width_controls_height"),
                                    lang.Word("height_controls_width"), lang.Word("fit_in_parent"),
                                    lang.Word("envelope_parent") };
    PropertyEnum(grid, lang.Word("aspect_mode"), pFitter->m_AspectMode, apModes, IM_ARRAYSIZE(apModes));
    PropertyFloat(grid, lang.Word("aspect_ratio"), pFitter->m_AspectRatio, 0.01f, 0.001f, 1000.0f);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawContentSizeFitterComponent(CEditor& editor, CEntity& entity,
                                                        CContentSizeFitterComponent* pFitter)
{
    if (!pFitter || !BeginPropertyGrid("##ContentSizeFitter"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const char* const apFitModes[] = { lang.Word("unconstrained"), lang.Word("min_size"), lang.Word("preferred_size") };
    PropertyEnum(grid, lang.Word("horizontal_fit"), pFitter->m_HorizontalFit, apFitModes, IM_ARRAYSIZE(apFitModes));
    PropertyEnum(grid, lang.Word("vertical_fit"), pFitter->m_VerticalFit, apFitModes, IM_ARRAYSIZE(apFitModes));
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawLayoutElementComponent(CEditor& editor, CEntity& entity, CLayoutElementComponent* pElement)
{
    if (!pElement || !BeginPropertyGrid("##LayoutElement"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyCheckbox(grid, lang.Word("ignore_layout"), pElement->m_IgnoreLayout);
    if (!pElement->m_IgnoreLayout)
    {
        const auto optionalRow = [&](const char* pLabel, float& value, float defaultValue)
        {
            PropertyLabel(pLabel, 0);
            ImGui::PushID(pLabel);
            bool enabled = value >= 0.0f;
            if (ImGui::Checkbox("##enabled", &enabled))
            {
                editor.SaveState();
                value = enabled ? defaultValue : -1.0f;
                grid.m_Changed = true;
            }
            if (enabled)
            {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(-FLT_MIN);
                float edited = value;
                if (ImGui::DragFloat("##value", &edited, 0.5f, 0.0f, 100000.0f, "%g"))
                {
                    value = std::max(0.0f, edited);
                    grid.m_Changed = true;
                }
                TrackActivation(grid);
            }
            ImGui::PopID();
        };
        const Vec2 currentSize = [&]()
        {
            const CUiRectTransformComponent* pRect = entity.GetRectTransformComponent();
            return pRect ? pRect->m_Size : Vec2{ 0.0f, 0.0f };
        }();
        optionalRow(lang.Word("min_width"), pElement->m_MinWidth, currentSize.x);
        optionalRow(lang.Word("min_height"), pElement->m_MinHeight, currentSize.y);
        optionalRow(lang.Word("preferred_width"), pElement->m_PreferredWidth, currentSize.x);
        optionalRow(lang.Word("preferred_height"), pElement->m_PreferredHeight, currentSize.y);
        optionalRow(lang.Word("flexible_width"), pElement->m_FlexibleWidth, 1.0f);
        optionalRow(lang.Word("flexible_height"), pElement->m_FlexibleHeight, 1.0f);
    }
    PropertyInt(grid, lang.Word("layout_priority"), pElement->m_LayoutPriority, 0, 0);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawEffectComponent(CEditor& editor, CEntity& entity, Color& effectColor, Vec2& effectDistance,
                                             bool& useGraphicAlpha)
{
    if (!BeginPropertyGrid("##ShadowEffect"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyColor(grid, lang.Word("effect_color"), effectColor);
    PropertyVec2(grid, lang.Word("effect_distance"), effectDistance, 0.1f);
    PropertyCheckbox(grid, lang.Word("use_graphic_alpha"), useGraphicAlpha);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawEventTriggerComponent(CEditor& editor, CEntity& entity, CEventTriggerComponent* pTrigger)
{
    if (!pTrigger)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const char* const apEventNames[] = { "PointerEnter", "PointerExit", "PointerDown", "PointerUp", "PointerClick",
                                         "BeginDrag",    "Drag",        "EndDrag",     "Drop",      "Select",
                                         "Deselect",     "Submit",      "Cancel" };
    int entryToRemove = -1;
    for (size_t entryIndex = 0; entryIndex < pTrigger->m_vEntries.size(); ++entryIndex)
    {
        SUiEventTriggerEntry& entry = pTrigger->m_vEntries[entryIndex];
        ImGui::PushID(static_cast<int>(entryIndex));
        const int eventIndex = std::clamp(static_cast<int>(entry.m_Event), 0, IM_ARRAYSIZE(apEventNames) - 1);
        const std::string title = std::string(apEventNames[eventIndex]) + " (BaseEventData)";
        DrawPersistentCalls(grid, title.c_str(), entry.m_vCalls);
        ImGui::SameLine();
        if (ImGui::SmallButton(lang.Word("remove")))
        {
            entryToRemove = static_cast<int>(entryIndex);
        }
        ImGui::PopID();
    }
    if (entryToRemove >= 0)
    {
        editor.SaveState();
        pTrigger->m_vEntries.erase(pTrigger->m_vEntries.begin() + entryToRemove);
        grid.m_Changed = true;
    }
    ImGui::Spacing();
    if (ImGui::Button(lang.Word("add_new_event_type"), ImVec2(-FLT_MIN, 0.0f)))
    {
        ImGui::OpenPopup("##AddEventType");
    }
    if (ImGui::BeginPopup("##AddEventType"))
    {
        for (int eventIndex = 0; eventIndex < IM_ARRAYSIZE(apEventNames); ++eventIndex)
        {
            const bool exists = std::any_of(pTrigger->m_vEntries.begin(), pTrigger->m_vEntries.end(),
                                            [eventIndex](const SUiEventTriggerEntry& entry)
                                            {
                                                return static_cast<int>(entry.m_Event) == eventIndex;
                                            });
            if (ImGui::MenuItem(apEventNames[eventIndex], nullptr, false, !exists))
            {
                editor.SaveState();
                SUiEventTriggerEntry entry;
                entry.m_Event = static_cast<EUiEventType>(eventIndex);
                pTrigger->m_vEntries.push_back(entry);
                grid.m_Changed = true;
            }
        }
        ImGui::EndPopup();
    }
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::PrepareAddedUiComponent(CEntity& entity, IComponent& component)
{
    switch (component.GetType())
    {
        case COMPONENT_BUTTON:
            AssignSelfTargetGraphic(entity, static_cast<CButtonComponent&>(component).m_Selectable);
            break;
        case COMPONENT_SLIDER:
            AssignSelfTargetGraphic(entity, static_cast<CSliderComponent&>(component).m_Selectable);
            break;
        case COMPONENT_TOGGLE:
            AssignSelfTargetGraphic(entity, static_cast<CToggleComponent&>(component).m_Selectable);
            break;
        case COMPONENT_INPUT_FIELD:
            AssignSelfTargetGraphic(entity, static_cast<CInputFieldComponent&>(component).m_Selectable);
            break;
        case COMPONENT_DROPDOWN:
            AssignSelfTargetGraphic(entity, static_cast<CDropdownComponent&>(component).m_Selectable);
            break;
        default:
            break;
    }
}
