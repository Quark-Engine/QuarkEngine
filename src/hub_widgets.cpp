#include "hub_widgets.h"

#include "editor/editor_theme.h"
#include "language_manager.h"

#include <algorithm>

bool CHubWidgets::Button(const char* pLabel, const ImVec2& size, const std::string& variant, bool disabled)
{
    if (!CThemeManager::PushVariant("button", variant, disabled))
    {
        return ImGui::Button(pLabel, size);
    }
    const bool clicked = ImGui::Button(pLabel, size);
    CThemeManager::PopVariant();
    return clicked;
}

float CHubWidgets::GetButtonWidth(const char* pLabel, float minWidth)
{
    return std::max(minWidth, ImGui::CalcTextSize(pLabel).x + ImGui::GetStyle().FramePadding.x * 4.0f);
}

bool CHubWidgets::BeginModal(const char* pTitle, bool& show, const ImVec2& size)
{
    if (show)
    {
        ImGui::OpenPopup(pTitle);
        show = false;
    }
    const ImVec2 screenSize = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(screenSize.x * 0.5f, screenSize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(pTitle, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove))
    {
        return false;
    }
    ImGui::Spacing();
    return true;
}

void CHubWidgets::DrawCard(const ImVec2& min, const ImVec2& max, bool isSelected, bool isHovered)
{
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec4& idleFill = isHovered ? style.HubCardHovered : style.HubCard;
    const ImVec4& fill = isSelected ? style.HubCardSelected : idleFill;
    const ImVec4& border = isSelected ? style.HubCardSelectedBorder : style.HubCardBorder;
    ImDrawList* pDrawList = ImGui::GetWindowDrawList();
    pDrawList->AddRectFilled(min, max, ImGui::ColorConvertFloat4ToU32(fill), style.HubCardRounding);
    if (style.HubCardBorderSize > 0.0f)
    {
        pDrawList->AddRect(min, max, ImGui::ColorConvertFloat4ToU32(border), style.HubCardRounding,
                           style.HubCardBorderSize);
    }
}

void CHubWidgets::DrawCenteredHint(const char* pText)
{
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const ImVec2 textSize = ImGui::CalcTextSize(pText);
    ImGui::SetCursorPos(ImVec2((available.x - textSize.x) * 0.5f, (available.y - textSize.y) * 0.5f));
    ImGui::TextDisabled("%s", pText);
}

void CHubWidgets::DrawError(const std::string& key)
{
    if (key.empty())
    {
        return;
    }
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.9f, 0.4f, 0.4f, 1.0f));
    ImGui::TextWrapped("%s", CLanguageManager::Get().Word(key));
    ImGui::PopStyleColor();
}

void CHubWidgets::DrawSeparator()
{
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
}
