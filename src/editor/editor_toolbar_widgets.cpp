#include "editor/editor_toolbar_widgets.h"

#include "editor/editor_theme.h"

#include <cmath>

namespace
{
    constexpr float ARROW_BUTTON_WIDTH = 14.0f;
    constexpr float LABEL_PADDING = 8.0f;
    constexpr float LABEL_ARROW_WIDTH = 14.0f;
    constexpr float TOOLBAR_PADDING = 6.0f;
    constexpr int STYLE_VAR_COUNT = 4;
} // anonymous

SToolbarArea CToolbarWidgets::Begin()
{
    const SToolbarArea area = { ImGui::GetCursorScreenPos(), ImGui::GetContentRegionAvail().x };
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    pDraw->AddRectFilled(area.m_Origin, ImVec2(area.m_Origin.x + area.m_Width, area.m_Origin.y + HEIGHT),
                         ImGui::GetColorU32(ImGuiCol_MenuBarBg));
    pDraw->AddLine(ImVec2(area.m_Origin.x, area.m_Origin.y + HEIGHT - 0.5f),
                   ImVec2(area.m_Origin.x + area.m_Width, area.m_Origin.y + HEIGHT - 0.5f),
                   ImGui::GetColorU32(ImGuiCol_Border));

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 4.0f);
    ImGui::SetCursorScreenPos(
        ImVec2(area.m_Origin.x + TOOLBAR_PADDING, area.m_Origin.y + (HEIGHT - BUTTON_HEIGHT) * 0.5f));
    return area;
}

void CToolbarWidgets::End(const SToolbarArea& area)
{
    ImGui::PopStyleVar(STYLE_VAR_COUNT);
    ImGui::SetCursorScreenPos(area.m_Origin);
    ImGui::Dummy(ImVec2(area.m_Width, HEIGHT));
}

ImVec2 CToolbarWidgets::ItemCenter()
{
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    return ImVec2(std::floor((min.x + max.x) * 0.5f) + 0.5f, std::floor((min.y + max.y) * 0.5f) + 0.5f);
}

void CToolbarWidgets::Tooltip(const char* pText)
{
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort))
    {
        ImGui::SetTooltip("%s", pText);
    }
}

void CToolbarWidgets::DrawDownArrow(const ImVec2& center, ImU32 color)
{
    ImGui::GetWindowDrawList()->AddTriangleFilled(ImVec2(center.x - 3.5f, center.y - 1.5f),
                                                  ImVec2(center.x + 3.5f, center.y - 1.5f),
                                                  ImVec2(center.x, center.y + 2.5f), color);
}

bool CToolbarWidgets::LabelButton(const char* pId, const char* pLabel, bool dropdown, float iconWidth)
{
    const float width = LabelButtonWidth(pLabel, dropdown, iconWidth);
    const bool clicked = ImGui::Button(pId, ImVec2(width, BUTTON_HEIGHT));

    const ImVec2 min = ImGui::GetItemRectMin();
    const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
    const float textY = std::floor(min.y + (BUTTON_HEIGHT - ImGui::GetFontSize()) * 0.5f);
    ImGui::GetWindowDrawList()->AddText(ImVec2(min.x + LABEL_PADDING + iconWidth, textY), color, pLabel);
    if (dropdown)
    {
        const float midY = std::floor(min.y + BUTTON_HEIGHT * 0.5f) + 0.5f;
        DrawDownArrow(ImVec2(min.x + width - LABEL_PADDING - 5.0f, midY), color);
    }
    return clicked;
}

bool CToolbarWidgets::LabelToggle(const char* pId, const char* pLabel, bool active)
{
    if (active)
    {
        CThemeManager::PushAccentButton();
    }
    const bool clicked = LabelButton(pId, pLabel, false);
    if (active)
    {
        CThemeManager::PopVariant();
    }
    return clicked;
}

bool CToolbarWidgets::ArrowButton(const char* pId)
{
    ImGui::SameLine(0.0f, 1.0f);
    const bool clicked = ImGui::Button(pId, ImVec2(ARROW_BUTTON_WIDTH, BUTTON_HEIGHT));
    DrawDownArrow(ItemCenter(), ImGui::GetColorU32(ImGuiCol_Text));
    return clicked;
}

float CToolbarWidgets::LabelButtonWidth(const char* pLabel, bool dropdown, float iconWidth)
{
    return std::round(LABEL_PADDING * 2.0f + iconWidth + ImGui::CalcTextSize(pLabel).x +
                      (dropdown ? LABEL_ARROW_WIDTH : 0.0f));
}

float CToolbarWidgets::ArrowButtonWidth()
{
    return ARROW_BUTTON_WIDTH + 1.0f;
}

void CToolbarWidgets::GroupSeparator()
{
    ImGui::SameLine(0.0f, GROUP_SPACING);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(pos.x, pos.y + 4.0f), ImVec2(pos.x, pos.y + BUTTON_HEIGHT - 4.0f),
                                        ImGui::GetColorU32(ImGuiCol_Separator), 1.0f);
    ImGui::Dummy(ImVec2(1.0f, BUTTON_HEIGHT));
    ImGui::SameLine(0.0f, GROUP_SPACING);
}

bool CToolbarWidgets::BeginDropdown(const char* pId, float anchorX)
{
    ImGui::SetNextWindowPos(ImVec2(anchorX, ImGui::GetItemRectMax().y + 3.0f));
    if (!ImGui::BeginPopup(pId))
    {
        return false;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 6.0f));
    return true;
}

void CToolbarWidgets::EndDropdown()
{
    ImGui::PopStyleVar();
    ImGui::EndPopup();
}
