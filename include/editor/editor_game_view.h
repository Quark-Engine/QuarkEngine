#ifndef __EDITOR_EDITOR_GAME_VIEW_H__
#define __EDITOR_EDITOR_GAME_VIEW_H__

#include "imgui.h"

#include <cstdint>

class CEditor;
class CPreferences;
class CViewportState;
struct SProjectBuildSettings;

struct SGameViewStats
{
    std::uint64_t m_DrawCalls = 0;
    std::uint64_t m_Vertices = 0;
    int m_SavedByBatching = 0;
    int m_VisibleMeshCount = 0;
    int m_CulledMeshCount = 0;
    int m_LightCount = 0;
};

struct SGameViewLayout
{
    ImVec2 m_RenderSize = { 0.0f, 0.0f };
    ImVec2 m_ImageSize = { 0.0f, 0.0f };
    float m_MinScale = 1.0f;
    float m_Scale = 1.0f;
};

class CGameView
{
public:
    static constexpr float MAX_SCALE = 5.0f;

    void Draw(CEditor& editor);

    int GetDisplay() const
    {
        return m_Display;
    }
    void SetStats(const SGameViewStats& stats)
    {
        m_Stats = stats;
    }
    void SetMaximized(bool maximized)
    {
        m_Maximized = maximized;
    }
    bool IsMaximized() const
    {
        return m_Maximized;
    }
    bool IsHovered() const
    {
        return m_Hovered;
    }
    void SetScale(float scale);
    SGameViewLayout ComputeLayout(const ImVec2& available, int aspectIndex,
                                  const SProjectBuildSettings& buildSettings) const;
    ImVec4 GetVisibleRect(const CViewportState& viewport) const;

private:
    void DrawToolbar(CEditor& editor);
    void DrawDisplayMenu();
    void DrawAspectMenu(CEditor& editor);
    void DrawScaleSlider();
    bool DrawOptions(CPreferences& preferences, float rightEdge);
    void DrawImage(CEditor& editor);
    void DrawMissingCamera(const CEditor& editor) const;
    void DrawStatistics(const CEditor& editor) const;
    ImVec2 UpdateNavigation(const CEditor& editor, const ImVec2& available);

    SGameViewStats m_Stats;
    SGameViewLayout m_Layout;
    ImVec2 m_VisiblePos = { 0.0f, 0.0f };
    ImVec2 m_VisibleSize = { 0.0f, 0.0f };
    ImVec2 m_Scroll = { 0.0f, 0.0f };
    float m_Scale = 1.0f;
    int m_Display = 0;
    bool m_FitScale = true;
    bool m_Maximized = false;
    bool m_Panning = false;
    bool m_Hovered = false;
    bool m_ScaleFromCenter = false;
};

#endif // __EDITOR_EDITOR_GAME_VIEW_H__
