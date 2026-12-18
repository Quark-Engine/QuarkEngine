#include "project_loading_screen.h"

#include "QuarkCore/QuarkCore.hpp"
#include "engine/loading_progress.h"
#include "qcImGui.h"

#include "imgui.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>

namespace
{
    constexpr float FADE_IN_SECONDS = 0.2f;
    constexpr float SPINNER_TURNS_PER_SECOND = 1.1f;
    constexpr float FULL_TURN = 6.28318531f;
    constexpr float SPINNER_ARC = 0.75f * FULL_TURN;
    constexpr int SPINNER_SEGMENTS = 48;

    ImU32 WithAlpha(int red, int green, int blue, float alpha)
    {
        return IM_COL32(red, green, blue, static_cast<int>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f));
    }

    std::string FitText(ImFont* pFont, float fontSize, const std::string& text, float maxWidth)
    {
        if (maxWidth <= 0.0f || pFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str()).x <= maxWidth)
        {
            return text;
        }
        const std::string ellipsis = "...";
        size_t start = 0;
        while (start < text.size() &&
               pFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, (ellipsis + text.substr(start)).c_str()).x > maxWidth)
        {
            ++start;
        }
        return ellipsis + text.substr(start);
    }
} // anonymous

CProjectLoadingScreen::~CProjectLoadingScreen()
{
    End();
}

void CProjectLoadingScreen::Begin(const std::string& projectRoot)
{
    m_ProjectRoot = std::filesystem::path(projectRoot).lexically_normal();
    m_StartTime = GetTime();
    m_Active = true;
    quark::CLoadingProgress::Get().Begin(&CProjectLoadingScreen::DrawFrame, this);
    do
    {
        Draw();
    }
    while (GetTime() - m_StartTime < FADE_IN_SECONDS && !WindowShouldClose());
}

void CProjectLoadingScreen::End()
{
    if (!m_Active)
    {
        return;
    }
    m_Active = false;
    quark::CLoadingProgress::Get().End();
}

void CProjectLoadingScreen::DrawFrame(void* pUser)
{
    static_cast<CProjectLoadingScreen*>(pUser)->Draw();
}

std::string CProjectLoadingScreen::FormatAsset(const std::string& asset) const
{
    if (asset.empty() || m_ProjectRoot.empty())
    {
        return asset;
    }
    const std::filesystem::path relative =
        std::filesystem::path(asset).lexically_normal().lexically_relative(m_ProjectRoot);
    if (relative.empty() || *relative.begin() == "..")
    {
        return asset;
    }
    return relative.generic_string();
}

void CProjectLoadingScreen::Draw()
{
    BeginDrawing();
    ClearBackground({ 0, 0, 0, 255 });
    QcImGuiBegin();
    const float elapsed = static_cast<float>(GetTime() - m_StartTime);
    const float alpha = std::clamp(elapsed / FADE_IN_SECONDS, 0.0f, 1.0f);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float unit = ImGui::GetFontSize();
    const float radius = unit * 0.9f;
    const float margin = unit * 2.4f;
    const ImVec2 center(margin + radius, display.y - margin - radius);
    ImDrawList* pDrawList = ImGui::GetForegroundDrawList();
    const float thickness = std::max(2.0f, unit * 0.18f);
    pDrawList->AddCircle(center, radius, WithAlpha(255, 255, 255, alpha * 0.12f), SPINNER_SEGMENTS, thickness);
    const float start = std::fmod(elapsed * SPINNER_TURNS_PER_SECOND, 1.0f) * FULL_TURN;
    pDrawList->PathArcTo(center, radius, start, start + SPINNER_ARC, SPINNER_SEGMENTS);
    pDrawList->PathStroke(WithAlpha(255, 255, 255, alpha * 0.9f), thickness);
    ImFont* pFont = ImGui::GetFont();
    const float titleSize = unit * 2.4f;
    const float assetSize = unit * 0.95f;
    const float textX = center.x + radius + unit * 1.2f;
    const float titleY = center.y - radius - titleSize * 0.75f;
    pDrawList->AddText(pFont, titleSize, ImVec2(textX, titleY), WithAlpha(255, 255, 255, alpha), "Loading...");
    const std::string asset = FitText(pFont, assetSize, FormatAsset(quark::CLoadingProgress::Get().GetCurrentAsset()),
                                      display.x - textX - margin);
    if (!asset.empty())
    {
        pDrawList->AddText(pFont, assetSize, ImVec2(textX, titleY + titleSize + unit * 0.2f),
                           WithAlpha(170, 170, 178, alpha), asset.c_str());
    }
    QcImGuiEnd();
    EndDrawing();
}
