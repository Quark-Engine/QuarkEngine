#include "engine/canvas_system.h"

#include "component.h"
#include "engine/canvas_controls.h"
#include "engine/canvas_geometry.h"
#include "engine/canvas_hierarchy.h"
#include "engine/canvas_text.h"
#include "engine/ui_text.h"
#include "engine/ui_text_editor.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

namespace quark::ui
{
    namespace
    {
        constexpr double DOUBLE_CLICK_TIME = 0.35;

        bool IsKeyTyped(KeyboardKey key)
        {
            return IsKeyPressed(key) || IsKeyPressedRepeat(key);
        }
    } // anonymous

    void CCanvasSystem::ActivateInputField(CScene& scene, int entityIndex)
    {
        if (!IsSelectableInteractable(scene, entityIndex))
        {
            return;
        }
        CInputFieldComponent* pField = scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        if (!pField || pField->m_IsFocused)
        {
            return;
        }
        const int entityId = scene.m_vEntities[entityIndex].m_Id;
        SetSelected(scene, entityIndex);
        const int focusedIndex = FindEntityIndexById(scene, entityId);
        pField = focusedIndex >= 0 ? scene.m_vEntities[focusedIndex].Get<CInputFieldComponent>() : nullptr;
        if (!pField || m_SelectedEntityIndex != focusedIndex)
        {
            return;
        }
        pField->m_IsFocused = true;
        pField->m_OriginalText = pField->m_Text;
        pField->m_CaretChangeTime = GetTime();
        pField->m_Scroll = { 0.0f, 0.0f };
        CUiTextEditor(*pField).SelectAll();
    }

    void CCanvasSystem::SetInputText(CScene& scene, int entityIndex, const std::string& text)
    {
        CInputFieldComponent* pField = scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        if (!pField || pField->m_Text == text)
        {
            return;
        }
        const std::string previousText = pField->m_Text;
        CUiTextEditor editor(*pField);
        editor.SelectAll();
        editor.EraseSelection();
        editor.Insert(text);
        if (pField->m_Text != previousText)
        {
            InvokePersistentCalls(scene, entityIndex, pField->m_vOnValueChanged, "value_changed");
        }
    }

    void CCanvasSystem::DeactivateInputField(CScene& scene, int entityIndex)
    {
        CInputFieldComponent* pField = entityIndex >= 0 && entityIndex < static_cast<int>(scene.m_vEntities.size())
            ? scene.m_vEntities[entityIndex].Get<CInputFieldComponent>()
            : nullptr;
        if (!pField || !pField->m_IsFocused)
        {
            return;
        }
        pField->m_IsFocused = false;
        pField->m_SelectionAnchor = pField->m_CaretPosition;
        pField->m_Scroll = { 0.0f, 0.0f };
        InvokePersistentCalls(scene, entityIndex, pField->m_vOnEndEdit, "end_edit");
    }

    void CCanvasSystem::SubmitInputField(CScene& scene, int entityIndex)
    {
        const int entityId = scene.m_vEntities[entityIndex].m_Id;
        InvokePersistentCalls(scene, entityIndex,
                              scene.m_vEntities[entityIndex].Get<CInputFieldComponent>()->m_vOnSubmit, "submit");
        DeactivateInputField(scene, FindEntityIndexById(scene, entityId));
    }

    bool CCanvasSystem::LayoutInputField(const CScene& scene, int entityIndex, const Vec2& canvasSize,
                                         STextBlock& outBlock, STextLayout& outLayout)
    {
        const CInputFieldComponent& field = *scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        const int textIndex = FindEntityIndexById(scene, field.m_TextId);
        const CTextComponent* pText = textIndex >= 0 ? scene.m_vEntities[textIndex].GetTextComponent() : nullptr;
        const int canvasIndex = FindCanvasForEntity(scene, entityIndex);
        if (!pText || canvasIndex < 0)
        {
            return false;
        }
        const float scale = std::max(0.001f, scene.m_vEntities[canvasIndex].GetCanvasComponent()->m_LayoutScale);
        const Rectangle rect = ComputeElementCanvasRect(scene, textIndex, canvasSize);
        outBlock = MakeTextBlock(*pText, { scale, scale }, { 0.0f, 0.0f, rect.width * scale, rect.height * scale });
        outBlock.m_pBitmapFont = AcquireBitmapFont(pText->m_Font);
        ConfigureInputBlock(outBlock, field);
        outLayout = LayoutTextBlock(outBlock);
        return true;
    }

    int CCanvasSystem::FindInputPosition(const CScene& scene, int entityIndex, const Vec2& canvasPoint,
                                         const Vec2& canvasSize)
    {
        const CInputFieldComponent& field = *scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        const int textIndex = FindEntityIndexById(scene, field.m_TextId);
        STextBlock block;
        STextLayout layout;
        Vec2 localPoint = { 0.0f, 0.0f };
        if (!LayoutInputField(scene, entityIndex, canvasSize, block, layout) ||
            !TransformCanvasPointToLocal(ComputeElementCanvasTransform(scene, textIndex, canvasSize), canvasPoint,
                                         localPoint))
        {
            return static_cast<int>(field.m_Text.size());
        }
        const Rectangle rect = ComputeElementCanvasRect(scene, textIndex, canvasSize);
        const float scale = rect.width > 0.0f ? block.m_Box.width / rect.width : 1.0f;
        const Vec2 point = { (localPoint.x + field.m_Scroll.x) * scale,
                             (rect.height - localPoint.y + field.m_Scroll.y) * scale };
        return CUiTextEditor::FromDisplayPosition(field, FindCaretPosition(block, layout, point));
    }

    void CCanvasSystem::PressInputField(CScene& scene, int entityIndex, const Vec2& canvasPoint, const Vec2& canvasSize)
    {
        CInputFieldComponent& field = *scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        const double now = GetTime();
        const int position = FindInputPosition(scene, entityIndex, canvasPoint, canvasSize);
        const bool doubleClick =
            field.m_IsFocused && now - m_InputPressTime <= DOUBLE_CLICK_TIME && position == m_InputPressPosition;
        m_InputPressPosition = position;
        m_InputPressTime = now;
        if (!field.m_IsFocused)
        {
            ActivateInputField(scene, entityIndex);
            return;
        }
        field.m_CaretChangeTime = now;
        CUiTextEditor editor(field);
        if (doubleClick)
        {
            editor.SelectWord(position);
            return;
        }
        editor.SetCaret(position, IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT));
    }

    void CCanvasSystem::DragInputField(CScene& scene, int entityIndex, const Vec2& canvasPoint, const Vec2& canvasSize)
    {
        CInputFieldComponent& field = *scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        if (!field.m_IsFocused)
        {
            return;
        }
        CUiTextEditor editor(field);
        editor.SetCaret(m_InputPressPosition, false);
        editor.SetCaret(FindInputPosition(scene, entityIndex, canvasPoint, canvasSize), true);
        field.m_CaretChangeTime = GetTime();
    }

    void CCanvasSystem::UpdateInputField(CScene& scene, int entityIndex, const Vec2& viewportSize)
    {
        CInputFieldComponent& field = *scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        const int entityId = scene.m_vEntities[entityIndex].m_Id;
        const std::string textBefore = field.m_Text;
        const int caretBefore = field.m_CaretPosition;
        const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        const bool control = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) || IsKeyDown(KEY_LEFT_SUPER) ||
            IsKeyDown(KEY_RIGHT_SUPER);
        const bool canceled = CUiNavigation::IsCancelPressed();
        bool submitted = false;
        CUiTextEditor editor(field);
        const auto moveToLine = [&](int offset)
        {
            STextBlock block;
            STextLayout layout;
            const int canvasIndex = FindCanvasForEntity(scene, entityIndex);
            if (!field.IsMultiLine() ||
                !LayoutInputField(scene, entityIndex, ResolveCanvasSize(scene, canvasIndex, viewportSize), block,
                                  layout))
            {
                editor.SetCaret(offset < 0 ? 0 : static_cast<int>(field.m_Text.size()), shift);
                return;
            }
            const int caret = CUiTextEditor::ToDisplayPosition(field, field.m_CaretPosition);
            const int line = FindTextLine(layout, caret) + offset;
            if (line < 0 || line >= static_cast<int>(layout.m_vLines.size()))
            {
                editor.SetCaret(offset < 0 ? 0 : static_cast<int>(field.m_Text.size()), shift);
                return;
            }
            const Vec2 point = { GetCaretPosition(block, layout, caret).x,
                                 layout.m_vLines[static_cast<size_t>(line)].m_Position.y + 1.0f };
            editor.SetCaret(CUiTextEditor::FromDisplayPosition(field, FindCaretPosition(block, layout, point)), shift);
        };
        const auto moveToEdge = [&](bool end)
        {
            STextBlock block;
            STextLayout layout;
            const int canvasIndex = FindCanvasForEntity(scene, entityIndex);
            int position = end ? static_cast<int>(field.m_Text.size()) : 0;
            if (!control && field.IsMultiLine() &&
                LayoutInputField(scene, entityIndex, ResolveCanvasSize(scene, canvasIndex, viewportSize), block,
                                 layout))
            {
                const int caret = CUiTextEditor::ToDisplayPosition(field, field.m_CaretPosition);
                const STextLine& line = layout.m_vLines[static_cast<size_t>(FindTextLine(layout, caret))];
                position = CUiTextEditor::FromDisplayPosition(field, end ? line.m_End : line.m_Start);
            }
            editor.SetCaret(position, shift);
        };

        for (int codepoint = GetCharPressed(); codepoint > 0; codepoint = GetCharPressed())
        {
            int byteCount = 0;
            const char* pBytes = CodepointToUTF8(codepoint, &byteCount);
            if (!field.m_ReadOnly && pBytes)
            {
                editor.Insert(std::string(pBytes, static_cast<size_t>(byteCount)));
            }
        }
        if (IsKeyTyped(KEY_BACKSPACE) && !field.m_ReadOnly)
        {
            editor.Erase(-1, control);
        }
        if (IsKeyTyped(KEY_DELETE) && !field.m_ReadOnly)
        {
            editor.Erase(1, control);
        }
        if (IsKeyTyped(KEY_LEFT))
        {
            editor.Move(-1, control, shift);
        }
        if (IsKeyTyped(KEY_RIGHT))
        {
            editor.Move(1, control, shift);
        }
        if (IsKeyTyped(KEY_UP))
        {
            moveToLine(-1);
        }
        if (IsKeyTyped(KEY_DOWN))
        {
            moveToLine(1);
        }
        if (IsKeyTyped(KEY_HOME))
        {
            moveToEdge(false);
        }
        if (IsKeyTyped(KEY_END))
        {
            moveToEdge(true);
        }
        if (control && IsKeyPressed(KEY_A))
        {
            editor.SelectAll();
        }
        if (control && (IsKeyPressed(KEY_C) || IsKeyPressed(KEY_X)) && editor.HasSelection() && !field.IsMasked())
        {
            SetClipboardText(editor.GetSelectedText().c_str());
        }
        if (control && IsKeyPressed(KEY_X) && !field.m_ReadOnly && !field.IsMasked())
        {
            editor.EraseSelection();
        }
        if (control && IsKeyTyped(KEY_V) && !field.m_ReadOnly)
        {
            const char* pClipboard = GetClipboardText();
            editor.Insert(pClipboard ? pClipboard : "");
        }
        if (IsKeyTyped(KEY_ENTER) || IsKeyTyped(KEY_KP_ENTER))
        {
            submitted = field.m_LineType != EUiInputLineType::MULTI_LINE_NEWLINE;
            if (!submitted && !field.m_ReadOnly)
            {
                editor.Insert("\n");
            }
        }
        if (canceled)
        {
            field.m_Text = field.m_OriginalText;
            editor.SetCaret(field.m_CaretPosition, false);
        }
        if (field.m_CaretPosition != caretBefore || field.m_Text != textBefore)
        {
            field.m_CaretChangeTime = GetTime();
        }
        if (field.m_Text != textBefore)
        {
            InvokePersistentCalls(scene, entityIndex, field.m_vOnValueChanged, "value_changed");
        }
        const int currentIndex = FindEntityIndexById(scene, entityId);
        if (currentIndex < 0 || !scene.m_vEntities[currentIndex].Get<CInputFieldComponent>())
        {
            return;
        }
        if (canceled)
        {
            DeactivateInputField(scene, currentIndex);
        }
        else if (submitted)
        {
            SubmitInputField(scene, currentIndex);
        }
    }

    void CCanvasSystem::SynchronizeTextInput(const CScene& scene)
    {
        const bool editing = std::any_of(scene.m_vEntities.begin(), scene.m_vEntities.end(),
                                         [](const CEntity& entity)
                                         {
                                             const CInputFieldComponent* pField = entity.Get<CInputFieldComponent>();
                                             return pField && pField->m_IsFocused;
                                         });
        if (editing && !IsTextInputActive())
        {
            m_TextInputStarted = StartTextInput();
        }
        else if (!editing && m_TextInputStarted)
        {
            StopTextInput();
            m_TextInputStarted = false;
        }
    }

    bool CCanvasSystem::OpenDropdown(CScene& scene, int entityIndex, const Vec2& viewportSize)
    {
        if (!IsSelectableInteractable(scene, entityIndex))
        {
            return false;
        }
        const int canvasIndex = FindCanvasForEntity(scene, entityIndex);
        return m_DropdownList.Open(scene, entityIndex, ResolveCanvasSize(scene, canvasIndex, viewportSize));
    }

    void CCanvasSystem::CloseDropdown(CScene& scene)
    {
        m_DropdownList.Close(scene);
    }

    void CCanvasSystem::SetDropdownValue(CScene& scene, int entityIndex, int value)
    {
        CDropdownComponent* pDropdown = scene.m_vEntities[entityIndex].Get<CDropdownComponent>();
        if (!pDropdown || pDropdown->ClampValue(value) == pDropdown->m_Value)
        {
            return;
        }
        pDropdown->m_Value = pDropdown->ClampValue(value);
        InvokePersistentCalls(scene, entityIndex, pDropdown->m_vOnValueChanged, "value_changed");
    }

    void CCanvasSystem::ChooseDropdownOption(CScene& scene, int option)
    {
        const int dropdownIndex = m_DropdownList.GetDropdownIndex(scene);
        m_DropdownList.Close(scene);
        SetDropdownValue(scene, dropdownIndex, option);
    }

    void CCanvasSystem::UpdateDropdownList(CScene& scene, bool pointerValid, const Vec2& canvasPoint,
                                           const Vec2& viewportSize)
    {
        const int canvasIndex = FindCanvasForEntity(scene, m_DropdownList.GetDropdownIndex(scene));
        const Vec2 canvasSize = ResolveCanvasSize(scene, canvasIndex, viewportSize);
        const bool inside = pointerValid && m_DropdownList.ContainsPoint(scene, canvasPoint, canvasSize);
        const float wheel = GetMouseWheelMove();
        if (inside && std::fabs(wheel) > 1e-4f)
        {
            m_DropdownList.Scroll(scene, -wheel * m_DropdownList.GetItemHeight(), canvasSize);
        }

        const int hoveredOption = inside ? m_DropdownList.FindOption(scene, canvasPoint, canvasSize) : -1;
        const int pressedOption = m_DropdownList.GetPressedOption();
        m_DropdownList.SetPointer(hoveredOption, pressedOption);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
        {
            if (!inside)
            {
                m_DropdownList.Close(scene);
                return;
            }
            m_DropdownList.SetPointer(hoveredOption, hoveredOption);
        }
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && pressedOption >= 0)
        {
            m_DropdownList.SetPointer(hoveredOption, -1);
            if (pressedOption == hoveredOption)
            {
                ChooseDropdownOption(scene, pressedOption);
                return;
            }
        }

        if (!m_KeyboardEnabled)
        {
            return;
        }
        const int direction = m_Navigation.Poll(GetTime());
        if (direction == 0 || direction == 2)
        {
            m_DropdownList.FocusOption(scene, m_DropdownList.GetFocusedOption() + (direction == 0 ? -1 : 1),
                                       canvasSize);
        }
        if (CUiNavigation::IsSubmitPressed())
        {
            ChooseDropdownOption(scene, m_DropdownList.GetFocusedOption());
        }
        else if (CUiNavigation::IsCancelPressed())
        {
            m_DropdownList.Close(scene);
        }
    }

    void CCanvasSystem::SetScrollPosition(CScene& scene, int entityIndex, const Vec2& normalizedPosition,
                                          const Vec2& viewportSize)
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return;
        }
        CScrollViewComponent* pScroll = scene.m_vEntities[entityIndex].GetScrollViewComponent();
        if (!pScroll)
        {
            return;
        }
        pScroll->m_NormalizedPosition = { std::clamp(normalizedPosition.x, 0.0f, 1.0f),
                                          std::clamp(normalizedPosition.y, 0.0f, 1.0f) };
        const int canvasIndex = FindCanvasForEntity(scene, entityIndex);
        const Vec2 canvasSize = ResolveCanvasSize(scene, canvasIndex, viewportSize);
        const Rectangle rect = ComputeElementCanvasRect(scene, entityIndex, canvasSize);
        const float maxScrollX = std::max(0.0f, pScroll->m_ContentSize.x - rect.width);
        const float maxScrollY = std::max(0.0f, pScroll->m_ContentSize.y - rect.height);
        pScroll->m_ScrollOffset.x = pScroll->m_NormalizedPosition.x * maxScrollX;
        pScroll->m_ScrollOffset.y = (1.0f - pScroll->m_NormalizedPosition.y) * maxScrollY;
    }

    void CCanvasSystem::SetToggleValue(CScene& scene, int entityIndex, bool isOn)
    {
        CToggleComponent* pToggle = scene.m_vEntities[entityIndex].GetToggleComponent();
        if (!pToggle || pToggle->m_IsOn == isOn)
        {
            return;
        }

        std::vector<int> vChangedIndices = { entityIndex };
        pToggle->m_IsOn = isOn;
        const int groupId = pToggle->m_GroupId;
        const int groupIndex = FindEntityIndexById(scene, groupId);
        const CToggleGroupComponent* pGroup =
            groupIndex >= 0 ? scene.m_vEntities[groupIndex].Get<CToggleGroupComponent>() : nullptr;
        if (pGroup && pGroup->m_Enabled)
        {
            bool anyOn = false;
            for (const CEntity& other : scene.m_vEntities)
            {
                const CToggleComponent* pOther = other.GetToggleComponent();
                if (pOther && pOther->m_Enabled && pOther->m_GroupId == groupId && pOther->m_IsOn)
                {
                    anyOn = true;
                    break;
                }
            }
            if (isOn || (!anyOn && !pGroup->m_AllowSwitchOff))
            {
                pToggle->m_IsOn = true;
                for (int otherIndex = 0; otherIndex < static_cast<int>(scene.m_vEntities.size()); ++otherIndex)
                {
                    CToggleComponent* pOther = scene.m_vEntities[otherIndex].GetToggleComponent();
                    if (otherIndex != entityIndex && pOther && pOther->m_GroupId == groupId && pOther->m_IsOn)
                    {
                        pOther->m_IsOn = false;
                        vChangedIndices.push_back(otherIndex);
                    }
                }
            }
        }
        if (pToggle->m_IsOn != isOn)
        {
            vChangedIndices.erase(vChangedIndices.begin());
        }

        for (int changedIndex : vChangedIndices)
        {
            if (changedIndex >= static_cast<int>(scene.m_vEntities.size()))
            {
                continue;
            }
            if (const CToggleComponent* pChanged = scene.m_vEntities[changedIndex].GetToggleComponent())
            {
                InvokePersistentCalls(scene, changedIndex, pChanged->m_vOnValueChanged, "value_changed");
            }
        }
    }

    void CCanvasSystem::SetSliderValue(CScene& scene, int entityIndex, float value)
    {
        CSliderComponent* pSlider = scene.m_vEntities[entityIndex].GetSliderComponent();
        if (!pSlider)
        {
            return;
        }
        const float clamped = pSlider->ClampValue(value);
        if (std::fabs(clamped - pSlider->m_Value) <= 1e-6f)
        {
            return;
        }
        pSlider->m_Value = clamped;
        InvokePersistentCalls(scene, entityIndex, pSlider->m_vOnValueChanged, "value_changed");
    }

    void CCanvasSystem::BeginSliderDrag(CScene& scene, int sliderIndex, const Vec2& canvasPoint, const Vec2& canvasSize)
    {
        CSliderComponent* pSlider = scene.m_vEntities[sliderIndex].GetSliderComponent();
        if (!pSlider)
        {
            return;
        }
        pSlider->m_DragOffset = { 0.0f, 0.0f };
        const int handleIndex = FindEntityIndexById(scene, pSlider->m_HandleRectId);
        if (handleIndex >= 0)
        {
            const Rectangle handleRect = ComputeElementCanvasRect(scene, handleIndex, canvasSize);
            const Mat4 handleTransform = ComputeElementCanvasTransform(scene, handleIndex, canvasSize);
            const CUiRectTransformComponent* pHandleRect = scene.m_vEntities[handleIndex].GetRectTransformComponent();
            Vec2 localPoint = { 0.0f, 0.0f };
            if (pHandleRect && TransformCanvasPointToLocal(handleTransform, canvasPoint, localPoint) &&
                localPoint.x >= 0.0f && localPoint.x <= handleRect.width && localPoint.y >= 0.0f &&
                localPoint.y <= handleRect.height)
            {
                pSlider->m_DragOffset = { localPoint.x - handleRect.width * pHandleRect->m_Pivot.x,
                                          localPoint.y - handleRect.height * pHandleRect->m_Pivot.y };
                return;
            }
        }
        UpdateSliderDrag(scene, sliderIndex, canvasPoint, canvasSize);
    }

    void CCanvasSystem::UpdateSliderDrag(CScene& scene, int sliderIndex, const Vec2& canvasPoint,
                                         const Vec2& canvasSize)
    {
        const CSliderComponent* pSlider = scene.m_vEntities[sliderIndex].GetSliderComponent();
        if (!pSlider)
        {
            return;
        }
        const int handleIndex = FindEntityIndexById(scene, pSlider->m_HandleRectId);
        const int fillIndex = FindEntityIndexById(scene, pSlider->m_FillRectId);
        int clickIndex = handleIndex >= 0 ? ParentIndexOf(scene, handleIndex) : -1;
        if (clickIndex < 0 && fillIndex >= 0)
        {
            clickIndex = ParentIndexOf(scene, fillIndex);
        }
        if (clickIndex < 0 || scene.m_vEntities[clickIndex].GetCanvasComponent())
        {
            clickIndex = sliderIndex;
        }

        const int axis = SliderAxis(pSlider->m_Direction);
        const Rectangle clickRect = ComputeElementCanvasRect(scene, clickIndex, canvasSize);
        const Mat4 clickTransform = ComputeElementCanvasTransform(scene, clickIndex, canvasSize);
        const float size = AxisValue({ clickRect.width, clickRect.height }, axis);
        Vec2 localPoint = { 0.0f, 0.0f };
        if (size <= 0.0f || !TransformCanvasPointToLocal(clickTransform, canvasPoint, localPoint))
        {
            return;
        }
        const float position =
            std::clamp((AxisValue(localPoint, axis) - AxisValue(pSlider->m_DragOffset, axis)) / size, 0.0f, 1.0f);
        const float normalized = IsSliderReversed(pSlider->m_Direction) ? 1.0f - position : position;
        SetSliderValue(scene, sliderIndex,
                       pSlider->m_MinValue + normalized * (pSlider->m_MaxValue - pSlider->m_MinValue));
    }
} // quark::ui
