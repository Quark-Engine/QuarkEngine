#ifndef __CANVAS_SELECTABLE_H__
#define __CANVAS_SELECTABLE_H__

#include "QuarkCore/QuarkCore.hpp"
#include "component.h"
#include "scene.h"

#include <string>

namespace quark::ui
{
    SUiGraphicRuntime* FindGraphicRuntime(CEntity& entity);
    Color MultiplyColor(const Color& first, const Color& second);
    const std::string& SelectionStateTrigger(const SUiAnimationTriggers& triggers, EUiSelectionState state);
    void SendAnimationTrigger(CEntity& entity, const std::string& trigger);
    void ApplySelectableTransition(CScene& scene, SUiSelectable& selectable, EUiSelectionState state, double now);
    void ClearSelectableTransition(CScene& scene, SUiSelectable& selectable, double now);
} // quark::ui

#endif // __CANVAS_SELECTABLE_H__
