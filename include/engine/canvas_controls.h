#ifndef __CANVAS_CONTROLS_H__
#define __CANVAS_CONTROLS_H__

#include "QuarkCore/QuarkCore.hpp"
#include "component.h"
#include "scene.h"

namespace quark::ui
{
    int SliderAxis(EUiSliderDirection direction);
    bool IsSliderReversed(EUiSliderDirection direction);
    float AxisValue(const Vec2& value, int axis);
    void SetAxisValue(Vec2& value, int axis, float axisValue);
    float SliderStepSize(const CSliderComponent& slider);
    CTextComponent* FindText(CScene& scene, int entityId);
    CImageComponent* FindImage(CScene& scene, int entityId);
    void ShowOption(CTextComponent* pText, CImageComponent* pImage, const SUiDropdownOption& option);
    void UpdateDrivenGraphics(CScene& scene, int elementIndex);
} // quark::ui

#endif // __CANVAS_CONTROLS_H__
