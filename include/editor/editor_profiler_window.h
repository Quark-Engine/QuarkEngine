#ifndef __EDITOR_EDITOR_PROFILER_WINDOW_H__
#define __EDITOR_EDITOR_PROFILER_WINDOW_H__

#include "engine/profiler.h"

#include "imgui.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

class CEditor;

class CProfilerWindow
{
public:
    void Draw(CEditor& editor);
    void SetDevice(const std::string& backendName, const std::string& gpuName);

    bool IsRecording() const
    {
        return m_Visible && m_Recording;
    }

    bool m_Visible = false;

private:
    enum class EView
    {
        HIERARCHY,
        TIMELINE
    };

    enum class EColumn
    {
        NAME,
        TOTAL_PERCENT,
        SELF_PERCENT,
        CALLS,
        TOTAL_MS,
        SELF_MS,
        COUNT
    };

    struct SChart
    {
        ImVec2 m_Min = {};
        ImVec2 m_Max = {};
        int m_HoveredFrame = -1;
    };

    using FCounterValue = float (*)(const quark::SProfilerCounters& counters);

    void SelectFrame(CEditor& editor, int position);
    void FollowLastFrame();
    int GetShownPosition() const;
    void RefreshShownFrame();
    bool IsNodeBefore(int leftIndex, int rightIndex) const;
    void SortNodeIndices(std::vector<int>& vIndices) const;
    void SortNodes();

    void DrawToolbar(CEditor& editor);
    void DrawCpuTab(CEditor& editor);
    void DrawRenderingTab(CEditor& editor);
    void DrawMemoryTab(CEditor& editor);
    static void DrawThreadsTab(const CEditor& editor);

    void DrawLegend();
    void DrawViewSelector();
    void DrawSplitter();
    SChart BeginChart(CEditor& editor, const char* pId, const ImVec2& size);
    void EndChart(const SChart& chart) const;
    void DrawCpuChart(CEditor& editor, const ImVec2& size);
    void DrawCpuTooltip(const quark::SProfilerFrame& frame) const;
    void DrawCounterChart(CEditor& editor, const char* pLabel, const char* pFormat, FCounterValue pfnValue);
    float GetCpuScale() const;

    void DrawHierarchy();
    void DrawHierarchyNode(int nodeIndex);
    void DrawHierarchySearch();
    void DrawNodeColumns(const quark::SProfilerNode& node) const;
    void DrawTimeline();
    void HandleTimelineInput(float left, float width);
    void DrawTimelineRuler(const ImVec2& position, float width, float height) const;

    std::array<bool, quark::PROFILER_CATEGORY_COUNT> m_aCategoryVisible = { true, true, true, true,
                                                                            true, true, true, true };
    std::array<char, 128> m_aSearch = {};
    std::string m_BackendName;
    std::string m_GpuName;
    quark::SProfilerFrame m_ShownFrame;
    std::vector<quark::SProfilerNode> m_vNodes;
    std::uint64_t m_SelectedFrame = 0;
    double m_LastRefreshTime = -1.0;
    float m_ChartHeight = 110.0f;
    float m_TimelineStart = 0.0f;
    float m_TimelineSpan = 0.0f;
    EView m_View = EView::HIERARCHY;
    EColumn m_SortColumn = EColumn::TOTAL_MS;
    bool m_SortDescending = true;
    bool m_HasSelection = false;
    bool m_Recording = true;
};

#endif // __EDITOR_EDITOR_PROFILER_WINDOW_H__
