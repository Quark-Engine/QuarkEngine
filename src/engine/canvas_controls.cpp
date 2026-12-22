#include "engine/canvas_controls.h"

#include "component.h"
#include "engine/canvas_hierarchy.h"
#include "engine/ui_text_editor.h"
#include "entity.h"
#include "scene.h"

#include <cstddef>

namespace quark::ui
{
    int SliderAxis(EUiSliderDirection direction)
    {
        return direction == EUiSliderDirection::LEFT_TO_RIGHT || direction == EUiSliderDirection::RIGHT_TO_LEFT ? 0 : 1;
    }

    bool IsSliderReversed(EUiSliderDirection direction)
    {
        return direction == EUiSliderDirection::RIGHT_TO_LEFT || direction == EUiSliderDirection::TOP_TO_BOTTOM;
    }

    float AxisValue(const Vec2& value, int axis)
    {
        return axis == 0 ? value.x : value.y;
    }

    void SetAxisValue(Vec2& value, int axis, float axisValue)
    {
        if (axis == 0)
        {
            value.x = axisValue;
        }
        else
        {
            value.y = axisValue;
        }
    }

    float SliderStepSize(const CSliderComponent& slider)
    {
        return slider.m_WholeNumbers ? 1.0f : (slider.m_MaxValue - slider.m_MinValue) * 0.1f;
    }

    CTextComponent* FindText(CScene& scene, int entityId)
    {
        const int entityIndex = FindEntityIndexById(scene, entityId);
        return entityIndex >= 0 ? scene.m_vEntities[entityIndex].GetTextComponent() : nullptr;
    }

    CImageComponent* FindImage(CScene& scene, int entityId)
    {
        const int entityIndex = FindEntityIndexById(scene, entityId);
        return entityIndex >= 0 ? scene.m_vEntities[entityIndex].GetImageComponent() : nullptr;
    }

    void ShowOption(CTextComponent* pText, CImageComponent* pImage, const SUiDropdownOption& option)
    {
        if (pText)
        {
            pText->m_Text = option.m_Text;
            pText->m_LocalizationKey.clear();
        }
        if (pImage)
        {
            pImage->m_SourceTexture = option.m_Sprite;
            pImage->m_Enabled = !option.m_Sprite.empty();
        }
    }

    void UpdateDrivenGraphics(CScene& scene, int elementIndex)
    {
        const CEntity& entity = scene.m_vEntities[elementIndex];
        if (const CInputFieldComponent* pField = entity.Get<CInputFieldComponent>())
        {
            ShowOption(FindText(scene, pField->m_TextId), nullptr, { CUiTextEditor::GetDisplayText(*pField), "" });
        }
        if (const CDropdownComponent* pDropdown = entity.Get<CDropdownComponent>())
        {
            const size_t value = static_cast<size_t>(pDropdown->ClampValue(pDropdown->m_Value));
            ShowOption(FindText(scene, pDropdown->m_CaptionTextId), FindImage(scene, pDropdown->m_CaptionImageId),
                       value < pDropdown->m_vOptions.size() ? pDropdown->m_vOptions[value] : SUiDropdownOption{});
        }
    }
} // quark::ui
