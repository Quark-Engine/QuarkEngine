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
    bool EditGuiColor4(CEditor& editor, const char* pLabel, Color& c)
    {
        static ImGuiID s_ActiveColorEditId = 0;
        float aRgba[4] = { c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f };
        const ImGuiID currentId = ImGui::GetID(pLabel);
        const bool colorChanged = ImGui::ColorEdit4(pLabel, aRgba, ImGuiColorEditFlags_NoInputs);
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
            s_ActiveColorEditId = currentId;
        }
        if (colorChanged)
        {
            if (s_ActiveColorEditId != currentId)
            {
                editor.SaveState();
                s_ActiveColorEditId = currentId;
            }
            c.r = static_cast<unsigned char>(std::clamp(aRgba[0] * 255.0f, 0.0f, 255.0f));
            c.g = static_cast<unsigned char>(std::clamp(aRgba[1] * 255.0f, 0.0f, 255.0f));
            c.b = static_cast<unsigned char>(std::clamp(aRgba[2] * 255.0f, 0.0f, 255.0f));
            c.a = static_cast<unsigned char>(std::clamp(aRgba[3] * 255.0f, 0.0f, 255.0f));
            return true;
        }
        if (s_ActiveColorEditId == currentId && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive())
        {
            s_ActiveColorEditId = 0;
        }
        return false;
    }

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
    const char* const apEventNames[] = { "PointerEnter", "PointerExit", "PointerDown", "PointerUp",
                                         "PointerClick", "BeginDrag",   "Drag",        "EndDrag",
                                         "Drop",         "Select",      "Deselect",    "Submit" };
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
        default:
            break;
    }
}

void CComponentUIHelper::DrawUiComponent(CEditor& editor, CEntity& entity, CUiComponent* pUi)
{
    if (!pUi)
    {
        return;
    }

    bool changed = false;

    const char* apWidgetTypes[] = { lang.Word("button"), lang.Word("inputfield"), lang.Word("combo") };
    int currentType = static_cast<int>(pUi->m_WidgetType);
    if (ImGui::Combo(lang.Word("widget_type"), &currentType, apWidgetTypes, IM_ARRAYSIZE(apWidgetTypes)))
    {
        editor.SaveState();
        pUi->m_WidgetType = static_cast<EGuiWidgetType>(currentType);
        auto pComponents = entity.GetComponents();
        auto pText = pComponents->GetComponentOfType<CTextComponent>();
        auto pRectTransform = pComponents->GetComponentOfType<CUiRectTransformComponent>();
        if (pUi->m_WidgetType == EGuiWidgetType::BUTTON)
        {
            if (pText)
            {
                pText->m_Text = "Button";
                pText->m_HorizontalAlignment = EUiTextAlignment::CENTER;
            }
            if (pRectTransform)
            {
                pRectTransform->m_Size = { 150.0f, 30.0f };
            }
        }
        else if (pUi->m_WidgetType == EGuiWidgetType::INPUT_FIELD)
        {
            pUi->m_Placeholder = "InputField";
            if (pText)
            {
                pText->m_Text.clear();
                pText->m_HorizontalAlignment = EUiTextAlignment::LEFT;
            }
            if (pRectTransform)
            {
                pRectTransform->m_Size = { 260.0f, 30.0f };
            }
        }
        else if (pUi->m_WidgetType == EGuiWidgetType::COMBO)
        {
            pUi->m_vItems = { "Combo" };
            pUi->m_SelectedIndex = 0;
            if (pText)
            {
                pText->m_Text = "Combo";
                pText->m_HorizontalAlignment = EUiTextAlignment::LEFT;
            }
            if (pRectTransform)
            {
                pRectTransform->m_Size = { 260.0f, 30.0f };
            }
        }
        changed = true;
    }

    if (pUi->m_WidgetType == EGuiWidgetType::BUTTON)
    {
        ImGui::Spacing();
        ImGui::Separator();
        bool interactable = pUi->m_Interactable;
        if (ImGui::Checkbox(lang.Word("interactable"), &interactable))
        {
            editor.SaveState();
            pUi->m_Interactable = interactable;
            changed = true;
        }

        const char* apTransitionOptions[] = { lang.Word("none"), lang.Word("color_tint") };
        int transition = static_cast<int>(pUi->m_Transition);
        if (ImGui::Combo(lang.Word("transition"), &transition, apTransitionOptions, IM_ARRAYSIZE(apTransitionOptions)))
        {
            editor.SaveState();
            pUi->m_Transition = static_cast<EGuiButtonTransition>(transition);
            changed = true;
        }

        const char* apTargetGraphics[] = { lang.Word("button_background") };
        int targetGraphic = 0;
        ImGui::BeginDisabled();
        ImGui::Combo(lang.Word("target_graphic"), &targetGraphic, apTargetGraphics, IM_ARRAYSIZE(apTargetGraphics));
        ImGui::EndDisabled();

        ImGui::BeginDisabled(pUi->m_Transition == EGuiButtonTransition::NONE);
        changed |= EditGuiColor4(editor, lang.Word("normal_color"), pUi->m_NormalColor);
        changed |= EditGuiColor4(editor, lang.Word("highlighted_color"), pUi->m_HighlightedColor);
        changed |= EditGuiColor4(editor, lang.Word("pressed_color"), pUi->m_PressedColor);
        changed |= EditGuiColor4(editor, lang.Word("selected_color"), pUi->m_SelectedColor);
        changed |= EditGuiColor4(editor, lang.Word("disabled_color"), pUi->m_DisabledColor);

        float colorMultiplier = pUi->m_ColorMultiplier;
        const bool colorMultChanged =
            ImGui::SliderFloat(lang.Word("color_multiplier"), &colorMultiplier, 0.0f, 2.0f, "%.2f");
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
        if (colorMultChanged)
        {
            pUi->m_ColorMultiplier = colorMultiplier;
            changed = true;
        }

        float fadeDuration = pUi->m_FadeDuration;
        const bool fadeDurationChanged =
            ImGui::SliderFloat(lang.Word("fade_duration"), &fadeDuration, 0.0f, 1.0f, "%.2f s");
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
        if (fadeDurationChanged)
        {
            pUi->m_FadeDuration = fadeDuration;
            changed = true;
        }
        ImGui::EndDisabled();

        ImGui::Spacing();
        ImGui::Separator();
        const char* apNavigationOptions[] = { lang.Word("automatic"), lang.Word("none") };
        int navigation = static_cast<int>(pUi->m_Navigation);
        if (ImGui::Combo(lang.Word("navigation"), &navigation, apNavigationOptions, IM_ARRAYSIZE(apNavigationOptions)))
        {
            editor.SaveState();
            pUi->m_Navigation = static_cast<EGuiButtonNavigation>(navigation);
            changed = true;
        }
        if (ImGui::Button(lang.Word("visualize"), ImVec2(-1.0f, 0.0f)))
        {
            editor.SaveState();
            pUi->m_ShowNavigationVisualization = !pUi->m_ShowNavigationVisualization;
            changed = true;
        }
    }

    if (pUi->m_WidgetType == EGuiWidgetType::INPUT_FIELD)
    {
        char aPhBuf[256] = {};
        std::snprintf(aPhBuf, sizeof(aPhBuf), "%s", pUi->m_Placeholder.c_str());
        const bool phChanged = ImGui::InputText(lang.Word("placeholder"), aPhBuf, sizeof(aPhBuf));
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
        if (phChanged)
        {
            pUi->m_Placeholder = aPhBuf;
            changed = true;
        }
    }
    else if (pUi->m_WidgetType == EGuiWidgetType::COMBO)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("%s", lang.Word("combo_items"));
        int removeIdx = -1;
        for (int i = 0; i < static_cast<int>(pUi->m_vItems.size()); ++i)
        {
            ImGui::PushID(i);
            char aItemBuf[256] = {};
            std::snprintf(aItemBuf, sizeof(aItemBuf), "%s", pUi->m_vItems[static_cast<size_t>(i)].c_str());
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 36.0f);
            const bool itemChanged = ImGui::InputText("##item", aItemBuf, sizeof(aItemBuf));
            if (ImGui::IsItemActivated())
            {
                editor.SaveState();
            }
            if (itemChanged)
            {
                pUi->m_vItems[static_cast<size_t>(i)] = aItemBuf;
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("X", ImVec2(28.0f, 0.0f)))
            {
                removeIdx = i;
            }
            ImGui::PopID();
        }
        if (removeIdx >= 0 && removeIdx < static_cast<int>(pUi->m_vItems.size()))
        {
            editor.SaveState();
            pUi->m_vItems.erase(pUi->m_vItems.begin() + removeIdx);
            if (pUi->m_SelectedIndex >= static_cast<int>(pUi->m_vItems.size()))
            {
                pUi->m_SelectedIndex = std::max(0, static_cast<int>(pUi->m_vItems.size()) - 1);
            }
            changed = true;
        }
        if (ImGui::Button(lang.Word("add_item"), ImVec2(-1.0f, 0.0f)))
        {
            editor.SaveState();
            pUi->m_vItems.push_back("New Item " + std::to_string(pUi->m_vItems.size() + 1));
            changed = true;
        }
        if (!pUi->m_vItems.empty())
        {
            int sel = std::clamp(pUi->m_SelectedIndex, 0, static_cast<int>(pUi->m_vItems.size()) - 1);
            const bool selChanged =
                ImGui::SliderInt(lang.Word("selected_index"), &sel, 0, static_cast<int>(pUi->m_vItems.size()) - 1);
            if (ImGui::IsItemActivated())
            {
                editor.SaveState();
            }
            if (selChanged)
            {
                pUi->m_SelectedIndex = sel;
                pUi->m_RuntimeDesc.m_SelectedIndex = sel;
                changed = true;
            }
        }
    }

    if (pUi->m_WidgetType == EGuiWidgetType::BUTTON)
    {
        ImGui::Spacing();
        ImGui::TextDisabled(lang.Word("clicks_in_play_mode_n"), pUi->m_RuntimeDesc.m_ClickCount);
    }

    if (changed)
    {
        pUi->m_Name = pUi->GetTypeName();
        auto pComponents = entity.GetComponents();
        pUi->SyncToRuntimeDesc(pComponents->GetComponentOfType<CUiRectTransformComponent>().get(),
                               pComponents->GetComponentOfType<CTextComponent>().get());
        editor.m_SceneDirty = true;
    }
}
