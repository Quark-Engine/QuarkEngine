#ifndef __ENGINE_UI_DROPDOWN_LIST_H__
#define __ENGINE_UI_DROPDOWN_LIST_H__

#include "QuarkCore/QuarkCore.hpp"
#include "component.h"
#include "scene.h"

namespace quark::ui
{
    class CUiDropdownList
    {
    public:
        static int FindItemIndex(const CScene& scene, const CDropdownComponent& dropdown);

        bool Open(CScene& scene, int dropdownIndex, const Vec2& canvasSize);
        void Close(CScene& scene);
        void Synchronize(CScene& scene);

        bool IsOpen() const
        {
            return m_DropdownId >= 0;
        }
        int GetDropdownIndex(const CScene& scene) const;
        int GetTemplateIndex(const CScene& scene) const;
        int GetItemIndex(const CScene& scene) const;
        int GetFocusedOption() const
        {
            return m_FocusedOption;
        }
        float GetItemHeight() const
        {
            return m_ItemHeight;
        }

        bool ContainsPoint(const CScene& scene, const Vec2& canvasPoint, const Vec2& canvasSize) const;
        int FindOption(const CScene& scene, const Vec2& canvasPoint, const Vec2& canvasSize) const;
        EUiSelectionState GetOptionState(int option) const;
        void SetPointer(int hoveredOption, int pressedOption);
        int GetPressedOption() const
        {
            return m_PressedOption;
        }
        void FocusOption(CScene& scene, int option, const Vec2& canvasSize);
        void Scroll(CScene& scene, float distance, const Vec2& canvasSize);

    private:
        const CDropdownComponent* FindDropdown(const CScene& scene) const;
        Vec2 ToTemplatePoint(const CScene& scene, const Vec2& canvasPoint, const Vec2& canvasSize,
                             Rectangle& outRect) const;
        void PlaceTemplate(CScene& scene, int templateIndex, float contentHeight, const Vec2& canvasSize);
        void Reset();

        int m_DropdownId = -1;
        int m_FocusedOption = 0;
        int m_HoveredOption = -1;
        int m_PressedOption = -1;
        float m_ItemTop = 0.0f;
        float m_ItemHeight = 0.0f;
        CUiRectTransformComponent m_SavedRect;
        CScrollViewComponent m_SavedScroll;
    };
} // quark::ui

#endif // __ENGINE_UI_DROPDOWN_LIST_H__
