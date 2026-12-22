#include "engine/ui_dropdown_list.h"

#include "engine/canvas_system.h"
#include "entity.h"

#include <algorithm>
#include <cmath>

namespace quark::ui
{
    namespace
    {
        int FindToggleIndex(const CScene& scene, int parentIndex, int depth)
        {
            for (int childIndex : scene.GetChildrenIndices(parentIndex))
            {
                if (scene.m_vEntities[static_cast<size_t>(childIndex)].GetToggleComponent())
                {
                    return childIndex;
                }
                const int nestedIndex = depth < 16 ? FindToggleIndex(scene, childIndex, depth + 1) : -1;
                if (nestedIndex >= 0)
                {
                    return nestedIndex;
                }
            }
            return -1;
        }

        float GetVerticalOverflow(const Rectangle& rect, const Vec2& canvasSize)
        {
            return std::max({ 0.0f, -rect.y, rect.y + rect.height - canvasSize.y });
        }

        void FlipVertically(CUiRectTransformComponent& rect)
        {
            const float anchorMin = rect.m_AnchorMin.y;
            rect.m_AnchorMin.y = 1.0f - rect.m_AnchorMax.y;
            rect.m_AnchorMax.y = 1.0f - anchorMin;
            rect.m_Pivot.y = 1.0f - rect.m_Pivot.y;
            rect.m_AnchoredPosition.y = -rect.m_AnchoredPosition.y;
        }
    } // anonymous

    int CUiDropdownList::FindItemIndex(const CScene& scene, const CDropdownComponent& dropdown)
    {
        const int templateIndex = scene.FindEntityIndexById(dropdown.m_TemplateId);
        return templateIndex >= 0 ? FindToggleIndex(scene, templateIndex, 0) : -1;
    }

    int CUiDropdownList::GetDropdownIndex(const CScene& scene) const
    {
        return IsOpen() ? scene.FindEntityIndexById(m_DropdownId) : -1;
    }

    const CDropdownComponent* CUiDropdownList::FindDropdown(const CScene& scene) const
    {
        const int dropdownIndex = GetDropdownIndex(scene);
        return dropdownIndex >= 0 ? scene.m_vEntities[static_cast<size_t>(dropdownIndex)].Get<CDropdownComponent>()
                                  : nullptr;
    }

    int CUiDropdownList::GetTemplateIndex(const CScene& scene) const
    {
        const CDropdownComponent* pDropdown = FindDropdown(scene);
        return pDropdown ? scene.FindEntityIndexById(pDropdown->m_TemplateId) : -1;
    }

    int CUiDropdownList::GetItemIndex(const CScene& scene) const
    {
        const CDropdownComponent* pDropdown = FindDropdown(scene);
        return pDropdown ? FindItemIndex(scene, *pDropdown) : -1;
    }

    void CUiDropdownList::Reset()
    {
        m_DropdownId = -1;
        m_HoveredOption = -1;
        m_PressedOption = -1;
    }

    void CUiDropdownList::PlaceTemplate(CScene& scene, int templateIndex, float contentHeight, const Vec2& canvasSize)
    {
        const CCanvasSystem& canvasSystem = CCanvasSystem::Get();
        CUiRectTransformComponent& rect =
            *scene.m_vEntities[static_cast<size_t>(templateIndex)].GetRectTransformComponent();
        const float fullHeight = canvasSystem.ComputeElementCanvasRect(scene, templateIndex, canvasSize).height;
        rect.m_Size.y -= std::max(0.0f, fullHeight - contentHeight);

        const float overflow =
            GetVerticalOverflow(canvasSystem.ComputeElementCanvasRect(scene, templateIndex, canvasSize), canvasSize);
        if (overflow <= 0.0f)
        {
            return;
        }
        FlipVertically(rect);
        const float flippedOverflow =
            GetVerticalOverflow(canvasSystem.ComputeElementCanvasRect(scene, templateIndex, canvasSize), canvasSize);
        if (flippedOverflow >= overflow)
        {
            FlipVertically(rect);
        }
        const float height = canvasSystem.ComputeElementCanvasRect(scene, templateIndex, canvasSize).height;
        rect.m_Size.y -= std::clamp(std::min(overflow, flippedOverflow), 0.0f, std::max(0.0f, height - m_ItemHeight));
    }

    bool CUiDropdownList::Open(CScene& scene, int dropdownIndex, const Vec2& canvasSize)
    {
        Close(scene);
        CDropdownComponent* pDropdown = scene.m_vEntities[static_cast<size_t>(dropdownIndex)].Get<CDropdownComponent>();
        const int templateIndex = pDropdown ? scene.FindEntityIndexById(pDropdown->m_TemplateId) : -1;
        const int itemIndex = pDropdown ? FindItemIndex(scene, *pDropdown) : -1;
        if (itemIndex < 0 || pDropdown->m_vOptions.empty() ||
            !scene.m_vEntities[static_cast<size_t>(templateIndex)].GetRectTransformComponent() ||
            !scene.m_vEntities[static_cast<size_t>(itemIndex)].GetRectTransformComponent())
        {
            return false;
        }

        CEntity& listEntity = scene.m_vEntities[static_cast<size_t>(templateIndex)];
        CScrollViewComponent* pScroll = listEntity.GetScrollViewComponent();
        m_SavedRect = *listEntity.GetRectTransformComponent();
        if (pScroll)
        {
            m_SavedScroll = *pScroll;
            pScroll->m_ScrollOffset = { 0.0f, 0.0f };
        }

        const CCanvasSystem& canvasSystem = CCanvasSystem::Get();
        const Rectangle listRect = canvasSystem.ComputeElementCanvasRect(scene, templateIndex, canvasSize);
        const Rectangle itemRect = canvasSystem.ComputeElementCanvasRect(scene, itemIndex, canvasSize);
        m_ItemHeight = std::max(1.0f, itemRect.height);
        m_ItemTop = std::max(0.0f, listRect.y + listRect.height - itemRect.y - itemRect.height);
        const float contentHeight = m_ItemTop * 2.0f + m_ItemHeight * static_cast<float>(pDropdown->m_vOptions.size());
        PlaceTemplate(scene, templateIndex, contentHeight, canvasSize);
        if (pScroll)
        {
            pScroll->m_Vertical = true;
            pScroll->m_ContentSize = { listRect.width, contentHeight };
        }

        m_DropdownId = scene.m_vEntities[static_cast<size_t>(dropdownIndex)].m_Id;
        pDropdown->m_IsOpen = true;
        FocusOption(scene, pDropdown->ClampValue(pDropdown->m_Value), canvasSize);
        return true;
    }

    void CUiDropdownList::Close(CScene& scene)
    {
        const int dropdownIndex = GetDropdownIndex(scene);
        const int templateIndex = GetTemplateIndex(scene);
        if (templateIndex >= 0)
        {
            CEntity& listEntity = scene.m_vEntities[static_cast<size_t>(templateIndex)];
            if (CUiRectTransformComponent* pRect = listEntity.GetRectTransformComponent())
            {
                *pRect = m_SavedRect;
            }
            if (CScrollViewComponent* pScroll = listEntity.GetScrollViewComponent())
            {
                *pScroll = m_SavedScroll;
            }
        }
        if (dropdownIndex >= 0)
        {
            if (CDropdownComponent* pDropdown =
                    scene.m_vEntities[static_cast<size_t>(dropdownIndex)].Get<CDropdownComponent>())
            {
                pDropdown->m_IsOpen = false;
            }
        }
        Reset();
    }

    void CUiDropdownList::Synchronize(CScene& scene)
    {
        if (!IsOpen())
        {
            return;
        }
        const CDropdownComponent* pDropdown = FindDropdown(scene);
        if (!pDropdown || !pDropdown->m_IsOpen)
        {
            Reset();
        }
        else if (!pDropdown->m_Enabled || pDropdown->m_vOptions.empty() || GetItemIndex(scene) < 0)
        {
            Close(scene);
        }
    }

    Vec2 CUiDropdownList::ToTemplatePoint(const CScene& scene, const Vec2& canvasPoint, const Vec2& canvasSize,
                                          Rectangle& outRect) const
    {
        const CCanvasSystem& canvasSystem = CCanvasSystem::Get();
        const int templateIndex = GetTemplateIndex(scene);
        outRect = canvasSystem.ComputeElementCanvasRect(scene, templateIndex, canvasSize);
        const Vec3 point = canvasSystem.ComputeElementCanvasTransform(scene, templateIndex, canvasSize).inverted() *
            Vec3{ canvasPoint.x, canvasPoint.y, 0.0f };
        return { point.x, outRect.height - point.y };
    }

    bool CUiDropdownList::ContainsPoint(const CScene& scene, const Vec2& canvasPoint, const Vec2& canvasSize) const
    {
        if (GetTemplateIndex(scene) < 0)
        {
            return false;
        }
        Rectangle rect = {};
        const Vec2 point = ToTemplatePoint(scene, canvasPoint, canvasSize, rect);
        return point.x >= 0.0f && point.x <= rect.width && point.y >= 0.0f && point.y <= rect.height;
    }

    int CUiDropdownList::FindOption(const CScene& scene, const Vec2& canvasPoint, const Vec2& canvasSize) const
    {
        if (!ContainsPoint(scene, canvasPoint, canvasSize))
        {
            return -1;
        }
        Rectangle rect = {};
        const Vec2 point = ToTemplatePoint(scene, canvasPoint, canvasSize, rect);
        const CScrollViewComponent* pScroll =
            scene.m_vEntities[static_cast<size_t>(GetTemplateIndex(scene))].GetScrollViewComponent();
        const float offset = point.y + (pScroll ? pScroll->m_ScrollOffset.y : 0.0f) - m_ItemTop;
        const int option = static_cast<int>(std::floor(offset / m_ItemHeight));
        const CDropdownComponent* pDropdown = FindDropdown(scene);
        return option >= 0 && option < static_cast<int>(pDropdown->m_vOptions.size()) ? option : -1;
    }

    EUiSelectionState CUiDropdownList::GetOptionState(int option) const
    {
        if (option == m_PressedOption && option == m_HoveredOption)
        {
            return EUiSelectionState::PRESSED;
        }
        if (option == m_HoveredOption)
        {
            return EUiSelectionState::HIGHLIGHTED;
        }
        return option == m_FocusedOption ? EUiSelectionState::SELECTED : EUiSelectionState::NORMAL;
    }

    void CUiDropdownList::SetPointer(int hoveredOption, int pressedOption)
    {
        m_HoveredOption = hoveredOption;
        m_PressedOption = pressedOption;
    }

    void CUiDropdownList::Scroll(CScene& scene, float distance, const Vec2& canvasSize)
    {
        const int templateIndex = GetTemplateIndex(scene);
        CScrollViewComponent* pScroll = templateIndex >= 0
            ? scene.m_vEntities[static_cast<size_t>(templateIndex)].GetScrollViewComponent()
            : nullptr;
        if (!pScroll)
        {
            return;
        }
        const float height = CCanvasSystem::Get().ComputeElementCanvasRect(scene, templateIndex, canvasSize).height;
        const float maxOffset = std::max(0.0f, pScroll->m_ContentSize.y - height);
        pScroll->m_ScrollOffset.y = std::clamp(pScroll->m_ScrollOffset.y + distance, 0.0f, maxOffset);
        pScroll->m_NormalizedPosition.y = maxOffset > 0.0f ? 1.0f - pScroll->m_ScrollOffset.y / maxOffset : 1.0f;
    }

    void CUiDropdownList::FocusOption(CScene& scene, int option, const Vec2& canvasSize)
    {
        const int templateIndex = GetTemplateIndex(scene);
        const CDropdownComponent* pDropdown = FindDropdown(scene);
        if (templateIndex < 0 || !pDropdown)
        {
            return;
        }
        m_FocusedOption = pDropdown->ClampValue(option);
        const CScrollViewComponent* pScroll =
            scene.m_vEntities[static_cast<size_t>(templateIndex)].GetScrollViewComponent();
        const float height = CCanvasSystem::Get().ComputeElementCanvasRect(scene, templateIndex, canvasSize).height;
        const float top =
            m_ItemHeight * static_cast<float>(m_FocusedOption) - (pScroll ? pScroll->m_ScrollOffset.y : 0.0f);
        const float bottom = top + m_ItemTop * 2.0f + m_ItemHeight;
        Scroll(scene, std::max(0.0f, bottom - height) + std::min(0.0f, top), canvasSize);
    }
} // quark::ui
