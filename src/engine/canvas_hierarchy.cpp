#include "engine/canvas_hierarchy.h"

#include "component.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <array>

namespace quark::ui
{
    namespace
    {
        bool IsEventHandler(const CEntity& entity)
        {
            if (FindSelectable(entity))
            {
                return true;
            }
            if (const CEventTriggerComponent* pTrigger = entity.Get<CEventTriggerComponent>();
                pTrigger && pTrigger->m_Enabled)
            {
                return true;
            }
            const CScrollViewComponent* pScroll = entity.GetScrollViewComponent();
            return pScroll && pScroll->m_Enabled;
        }
    } // anonymous

    int FindEntityIndexById(const CScene& scene, int id)
    {
        return scene.FindEntityIndexById(id);
    }

    int ParentIndexOf(const CScene& scene, int entityIndex)
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return -1;
        }
        const int parentId = scene.m_vEntities[entityIndex].m_ParentId;
        if (parentId < 0)
        {
            return -1;
        }
        return parentId < static_cast<int>(scene.m_vEntities.size()) ? parentId : FindEntityIndexById(scene, parentId);
    }

    const SUiSelectable* FindSelectable(const CEntity& entity)
    {
        if (const CButtonComponent* pButton = entity.GetButtonComponent(); pButton && pButton->m_Enabled)
        {
            return &pButton->m_Selectable;
        }
        if (const CSliderComponent* pSlider = entity.GetSliderComponent(); pSlider && pSlider->m_Enabled)
        {
            return &pSlider->m_Selectable;
        }
        if (const CToggleComponent* pToggle = entity.GetToggleComponent(); pToggle && pToggle->m_Enabled)
        {
            return &pToggle->m_Selectable;
        }
        if (const CInputFieldComponent* pField = entity.Get<CInputFieldComponent>(); pField && pField->m_Enabled)
        {
            return &pField->m_Selectable;
        }
        if (const CDropdownComponent* pDropdown = entity.Get<CDropdownComponent>(); pDropdown && pDropdown->m_Enabled)
        {
            return &pDropdown->m_Selectable;
        }
        return nullptr;
    }

    SUiSelectable* FindSelectable(CEntity& entity)
    {
        return const_cast<SUiSelectable*>(FindSelectable(static_cast<const CEntity&>(entity)));
    }

    SUiSelectable* FindAnySelectable(CEntity& entity, bool& outEnabled)
    {
        if (CButtonComponent* pButton = entity.GetButtonComponent())
        {
            outEnabled = pButton->m_Enabled;
            return &pButton->m_Selectable;
        }
        if (CSliderComponent* pSlider = entity.GetSliderComponent())
        {
            outEnabled = pSlider->m_Enabled;
            return &pSlider->m_Selectable;
        }
        if (CToggleComponent* pToggle = entity.GetToggleComponent())
        {
            outEnabled = pToggle->m_Enabled;
            return &pToggle->m_Selectable;
        }
        if (CInputFieldComponent* pField = entity.Get<CInputFieldComponent>())
        {
            outEnabled = pField->m_Enabled;
            return &pField->m_Selectable;
        }
        if (CDropdownComponent* pDropdown = entity.Get<CDropdownComponent>())
        {
            outEnabled = pDropdown->m_Enabled;
            return &pDropdown->m_Selectable;
        }
        outEnabled = false;
        return nullptr;
    }

    int FindEventHandlerIndex(const CScene& scene, int hitIndex)
    {
        int current = hitIndex;
        int depth = 0;
        while (current >= 0 && current < static_cast<int>(scene.m_vEntities.size()) && depth++ < 64)
        {
            const CEntity& entity = scene.m_vEntities[current];
            if (IsEventHandler(entity))
            {
                return current;
            }
            if (entity.GetCanvasComponent())
            {
                break;
            }
            current = ParentIndexOf(scene, current);
        }
        return -1;
    }

    bool IsWithin(const CScene& scene, int entityIndex, int ancestorIndex)
    {
        for (int depth = 0; entityIndex >= 0 && depth < 64; ++depth)
        {
            if (entityIndex == ancestorIndex)
            {
                return true;
            }
            entityIndex = ParentIndexOf(scene, entityIndex);
        }
        return false;
    }

    int FindTemplateIndex(const CScene& scene, int entityIndex)
    {
        int ancestorIndex = entityIndex;
        for (int depth = 0; ancestorIndex >= 0 && depth < 64; ++depth)
        {
            const CDropdownComponent* pDropdown = scene.m_vEntities[ancestorIndex].Get<CDropdownComponent>();
            const int templateIndex = pDropdown ? FindEntityIndexById(scene, pDropdown->m_TemplateId) : -1;
            if (templateIndex >= 0 && IsWithin(scene, entityIndex, templateIndex))
            {
                return templateIndex;
            }
            ancestorIndex = ParentIndexOf(scene, ancestorIndex);
        }
        return -1;
    }

    CInputFieldComponent* FindOwningInputField(CScene& scene, int entityIndex)
    {
        const int entityId = scene.m_vEntities[entityIndex].m_Id;
        int ancestorIndex = ParentIndexOf(scene, entityIndex);
        for (int depth = 0; ancestorIndex >= 0 && depth < 64; ++depth)
        {
            CInputFieldComponent* pField = scene.m_vEntities[ancestorIndex].Get<CInputFieldComponent>();
            if (pField && (pField->m_TextId == entityId || pField->m_PlaceholderId == entityId))
            {
                return pField;
            }
            ancestorIndex = ParentIndexOf(scene, ancestorIndex);
        }
        return nullptr;
    }

    bool HasMaskGraphic(const CEntity& entity)
    {
        const CImageComponent* pImage = entity.GetImageComponent();
        const CPanelComponent* pPanel = entity.GetPanelComponent();
        return (pImage && pImage->m_Enabled) || (pPanel && pPanel->m_Enabled);
    }

    Rectangle ApplyRectMaskPadding(const CRectMask2DComponent* pRectMask, Rectangle rect)
    {
        if (!pRectMask)
        {
            return rect;
        }
        rect.x += pRectMask->m_aPadding[0];
        rect.y += pRectMask->m_aPadding[1];
        rect.width = std::max(0.0f, rect.width - pRectMask->m_aPadding[0] - pRectMask->m_aPadding[2]);
        rect.height = std::max(0.0f, rect.height - pRectMask->m_aPadding[1] - pRectMask->m_aPadding[3]);
        return rect;
    }

    const CRectMask2DComponent* GetActiveRectMask(const CEntity& entity)
    {
        const CRectMask2DComponent* pRectMask = entity.Get<CRectMask2DComponent>();
        return pRectMask && pRectMask->m_Enabled ? pRectMask : nullptr;
    }

    bool IsElementMaskable(const CEntity& entity)
    {
        const CImageComponent* pImage = entity.GetImageComponent();
        if (pImage && pImage->m_Enabled && !pImage->m_Maskable)
        {
            return false;
        }
        const CTextComponent* pText = entity.GetTextComponent();
        return !(pText && pText->m_Enabled && !pText->m_Maskable);
    }

    bool IsRaycastGraphic(const CEntity& entity, std::array<float, 4>& aOutPadding)
    {
        aOutPadding = {};
        if (const CImageComponent* pImage = entity.GetImageComponent();
            pImage && pImage->m_Enabled && pImage->m_RaycastTarget)
        {
            aOutPadding = pImage->m_aRaycastPadding;
            return true;
        }
        if (const CPanelComponent* pPanel = entity.GetPanelComponent();
            pPanel && pPanel->m_Enabled && pPanel->m_RaycastTarget)
        {
            return true;
        }
        if (const CTextComponent* pText = entity.GetTextComponent();
            pText && pText->m_Enabled && pText->m_RaycastTarget)
        {
            return true;
        }
        if (const CScrollViewComponent* pScroll = entity.GetScrollViewComponent();
            pScroll && pScroll->m_Enabled && pScroll->m_RaycastTarget)
        {
            return true;
        }
        const CProgressBarComponent* pProgress = entity.GetProgressBarComponent();
        return pProgress && pProgress->m_Enabled && pProgress->m_RaycastTarget;
    }
} // quark::ui
