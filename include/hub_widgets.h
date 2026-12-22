#ifndef __HUB_WIDGETS_H__
#define __HUB_WIDGETS_H__

#include "imgui.h"

#include <string>

class CHubWidgets
{
public:
    static bool Button(const char* pLabel, const ImVec2& size, const std::string& variant, bool disabled = false);
    static float GetButtonWidth(const char* pLabel, float minWidth);
    static bool BeginModal(const char* pTitle, bool& show, const ImVec2& size);
    static void DrawCard(const ImVec2& min, const ImVec2& max, bool isSelected, bool isHovered);
    static void DrawCenteredHint(const char* pText);
    static void DrawError(const std::string& key);
    static void DrawSeparator();
};

#endif // __HUB_WIDGETS_H__
