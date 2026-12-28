#ifndef __EDITOR_EDITOR_TOOLBAR_WIDGETS_H__
#define __EDITOR_EDITOR_TOOLBAR_WIDGETS_H__

#include "imgui.h"

struct SToolbarArea
{
    ImVec2 m_Origin;
    float m_Width = 0.0f;
};

class CToolbarWidgets
{
public:
    static constexpr float HEIGHT = 30.0f;
    static constexpr float BUTTON_HEIGHT = 22.0f;
    static constexpr float GROUP_SPACING = 6.0f;

    static SToolbarArea Begin();
    static void End(const SToolbarArea& area);

    static ImVec2 ItemCenter();
    static void Tooltip(const char* pText);
    static void DrawDownArrow(const ImVec2& center, ImU32 color);
    static bool LabelButton(const char* pId, const char* pLabel, bool dropdown, float iconWidth = 0.0f);
    static bool LabelToggle(const char* pId, const char* pLabel, bool active);
    static bool ArrowButton(const char* pId);
    static float LabelButtonWidth(const char* pLabel, bool dropdown, float iconWidth = 0.0f);
    static float ArrowButtonWidth();
    static void GroupSeparator();
    static bool BeginDropdown(const char* pId, float anchorX);
    static void EndDropdown();
};

#endif // __EDITOR_EDITOR_TOOLBAR_WIDGETS_H__
