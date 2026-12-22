#ifndef __CANVAS_HIERARCHY_H__
#define __CANVAS_HIERARCHY_H__

#include "component.h"
#include "scene.h"

#include <array>

namespace quark::ui
{
    int FindEntityIndexById(const CScene& scene, int id);
    int ParentIndexOf(const CScene& scene, int entityIndex);
    const SUiSelectable* FindSelectable(const CEntity& entity);
    SUiSelectable* FindSelectable(CEntity& entity);
    SUiSelectable* FindAnySelectable(CEntity& entity, bool& outEnabled);
    int FindEventHandlerIndex(const CScene& scene, int hitIndex);
    bool IsWithin(const CScene& scene, int entityIndex, int ancestorIndex);
    int FindTemplateIndex(const CScene& scene, int entityIndex);
    CInputFieldComponent* FindOwningInputField(CScene& scene, int entityIndex);
    bool HasMaskGraphic(const CEntity& entity);
    Rectangle ApplyRectMaskPadding(const CRectMask2DComponent* pRectMask, Rectangle rect);
    const CRectMask2DComponent* GetActiveRectMask(const CEntity& entity);
    bool IsElementMaskable(const CEntity& entity);
    bool IsRaycastGraphic(const CEntity& entity, std::array<float, 4>& aOutPadding);
} // quark::ui

#endif // __CANVAS_HIERARCHY_H__
