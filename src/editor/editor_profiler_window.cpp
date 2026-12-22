#include "editor/editor_profiler_window.h"

#include "editor/editor.h"
#include "editor/editor_state.h"
#include "editor/editor_theme.h"
#include "engine/cpu_task_pool.h"
#include "language_manager.h"
#include "scripting/script_engine.h"

#include "imgui_internal.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <deque>
#include <iterator>

#define lang CLanguageManager::Get()

using quark::CProfiler;
using quark::EProfilerCategory;
using quark::PROFILER_CATEGORY_COUNT;
using quark::SProfilerCounters;
using quark::SProfilerFrame;
using quark::SProfilerNode;
using quark::SProfilerRecord;

namespace
{
    constexpr float LEGEND_WIDTH = 270.0f;
    constexpr float LEGEND_SWATCH_SIZE = 10.0f;
    constexpr float MIN_CHART_HEIGHT = 60.0f;
    constexpr float MAX_CHART_HEIGHT = 400.0f;
    constexpr float SPLITTER_HEIGHT = 6.0f;
    constexpr float COUNTER_CHART_HEIGHT = 64.0f;
    constexpr float GRID_LABEL_SPACING = 20.0f;
    constexpr float TIMELINE_ROW_HEIGHT = 20.0f;
    constexpr float TIMELINE_RULER_HEIGHT = 20.0f;
    constexpr float TIMELINE_TICK_SPACING = 80.0f;
    constexpr float MIN_TIMELINE_SPAN = 0.01f;
    constexpr double LIVE_REFRESH_INTERVAL = 0.25;
    constexpr float SCALE_PERCENTILE = 0.95f;

    constexpr ImU32 COLOR_SURFACE = IM_COL32(36, 36, 36, 255);
    constexpr ImU32 COLOR_GRID = IM_COL32(255, 255, 255, 46);
    constexpr ImU32 COLOR_INK = IM_COL32(239, 239, 239, 255);
    constexpr ImU32 COLOR_INK_SECONDARY = IM_COL32(176, 176, 176, 255);
    constexpr ImU32 COLOR_LABEL_BACKGROUND = IM_COL32(24, 24, 24, 190);
    constexpr ImU32 COLOR_SELECTED_FRAME = IM_COL32(255, 255, 255, 170);
    constexpr ImU32 COLOR_HOVERED_FRAME = IM_COL32(255, 255, 255, 60);
    constexpr ImU32 COLOR_LINE = IM_COL32(51, 140, 237, 255);
    constexpr ImU32 COLOR_LINE_FILL = IM_COL32(51, 140, 237, 60);
    constexpr ImU32 COLOR_RECORD = IM_COL32(220, 60, 61, 255);

    constexpr std::array<ImU32, PROFILER_CATEGORY_COUNT> CATEGORY_COLORS = {
        IM_COL32(51, 140, 237, 255),  IM_COL32(231, 102, 36, 255), IM_COL32(0, 168, 136, 255),
        IM_COL32(210, 142, 5, 255),   IM_COL32(226, 77, 139, 255), IM_COL32(10, 172, 35, 255),
        IM_COL32(152, 135, 239, 255), IM_COL32(128, 128, 128, 255)
    };

    constexpr std::array<const char*, PROFILER_CATEGORY_COUNT> CATEGORY_KEYS = {
        "scripts", "rendering", "physics", "animation", "ui", "profiler_editor", "profiler_present", "profiler_others"
    };

    ImU32 GetCategoryColor(EProfilerCategory category)
    {
        return CATEGORY_COLORS[static_cast<std::size_t>(category)];
    }

    float GetPercent(float valueMs, float totalMs)
    {
        return totalMs > 0.0f ? valueMs / totalMs * 100.0f : 0.0f;
    }

    float GetFps(float frameMs)
    {
        return frameMs > 0.0f ? 1000.0f / frameMs : 0.0f;
    }

    void DrawSwatch(ImU32 color, bool filled)
    {
        const ImVec2 position = ImGui::GetCursorScreenPos();
        const float top = position.y + std::floor((ImGui::GetTextLineHeight() - LEGEND_SWATCH_SIZE) * 0.5f);
        const ImVec2 swatchMin(position.x, top);
        const ImVec2 swatchMax(position.x + LEGEND_SWATCH_SIZE, top + LEGEND_SWATCH_SIZE);
        if (filled)
        {
            ImGui::GetWindowDrawList()->AddRectFilled(swatchMin, swatchMax, color, 2.0f);
        }
        else
        {
            ImGui::GetWindowDrawList()->AddRect(swatchMin, swatchMax, color, 2.0f);
        }
        ImGui::Dummy(ImVec2(LEGEND_SWATCH_SIZE, ImGui::GetTextLineHeight()));
        ImGui::SameLine();
    }

    void DrawChartLabel(const ImVec2& position, ImU32 color, const char* pText)
    {
        ImDrawList* pDraw = ImGui::GetWindowDrawList();
        const ImVec2 size = ImGui::CalcTextSize(pText);
        pDraw->AddRectFilled(ImVec2(position.x - 3.0f, position.y),
                             ImVec2(position.x + size.x + 3.0f, position.y + size.y), COLOR_LABEL_BACKGROUND, 2.0f);
        pDraw->AddText(position, color, pText);
    }

    float GetBarWidth(const ImVec2& chartMin, const ImVec2& chartMax)
    {
        return (chartMax.x - chartMin.x) / static_cast<float>(CProfiler::MAX_FRAME_COUNT);
    }

    float GetTickStep(float minimumStep)
    {
        const float magnitude = std::pow(10.0f, std::floor(std::log10(minimumStep)));
        for (const float factor : { 1.0f, 2.0f, 5.0f })
        {
            if (magnitude * factor >= minimumStep)
            {
                return magnitude * factor;
            }
        }
        return magnitude * 10.0f;
    }
} // anonymous

void CProfilerWindow::SetDevice(const std::string& backendName, const std::string& gpuName)
{
    m_BackendName = backendName;
    m_GpuName = gpuName;
}

void CProfilerWindow::Draw(CEditor& editor)
{
    if (!m_Visible)
    {
        return;
    }
    const quark::SProfilerScope profilerScope("Profiler", EProfilerCategory::EDITOR);
    ImGui::SetNextWindowSize(ImVec2(1000.0f, 560.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    const std::string title = std::string(lang.Word("profiler")) + "###ProfilerWindow";
    if (!ImGui::Begin(title.c_str(), &m_Visible))
    {
        ImGui::End();
        return;
    }
    RefreshShownFrame();
    DrawToolbar(editor);
    if (ImGui::BeginTabBar("##ProfilerTabs"))
    {
        if (ImGui::BeginTabItem("CPU"))
        {
            DrawCpuTab(editor);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(lang.Word("rendering")))
        {
            DrawRenderingTab(editor);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(lang.Word("profiler_memory")))
        {
            DrawMemoryTab(editor);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(lang.Word("profiler_threads")))
        {
            DrawThreadsTab(editor);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

void CProfilerWindow::SelectFrame(CEditor& editor, int position)
{
    const std::deque<SProfilerFrame>& frames = CProfiler::Get().GetFrames();
    if (frames.empty())
    {
        return;
    }
    const int lastPosition = static_cast<int>(frames.size()) - 1;
    m_SelectedFrame = frames[static_cast<std::size_t>(std::clamp(position, 0, lastPosition))].m_Index;
    m_HasSelection = true;
    m_Recording = false;
    if (editor.m_IsPlaying && !editor.m_IsPaused)
    {
        editor.m_IsPaused = true;
        quark::script::CScriptEngine::Get().SetCursorLocked(false);
    }
}

void CProfilerWindow::FollowLastFrame()
{
    m_HasSelection = false;
    m_LastRefreshTime = -1.0;
}

int CProfilerWindow::GetShownPosition() const
{
    const std::deque<SProfilerFrame>& frames = CProfiler::Get().GetFrames();
    if (frames.empty())
    {
        return -1;
    }
    if (m_HasSelection)
    {
        if (const SProfilerFrame* pFrame = CProfiler::Get().FindFrame(m_SelectedFrame))
        {
            return static_cast<int>(pFrame->m_Index - frames.front().m_Index);
        }
    }
    return static_cast<int>(frames.size()) - 1;
}

void CProfilerWindow::RefreshShownFrame()
{
    const std::deque<SProfilerFrame>& frames = CProfiler::Get().GetFrames();
    if (frames.empty())
    {
        m_ShownFrame = {};
        m_vNodes.clear();
        m_LastRefreshTime = -1.0;
        return;
    }
    const SProfilerFrame& frame = frames[static_cast<std::size_t>(GetShownPosition())];
    const double now = ImGui::GetTime();
    const bool waiting =
        m_Recording && !m_HasSelection && m_LastRefreshTime >= 0.0 && now - m_LastRefreshTime < LIVE_REFRESH_INTERVAL;
    if (!m_vNodes.empty() && (waiting || frame.m_Index == m_ShownFrame.m_Index))
    {
        return;
    }
    m_ShownFrame = frame;
    m_vNodes = CProfiler::BuildHierarchy(m_ShownFrame);
    m_LastRefreshTime = now;
    m_TimelineStart = 0.0f;
    m_TimelineSpan = 0.0f;
    SortNodes();
}

bool CProfilerWindow::IsNodeBefore(int leftIndex, int rightIndex) const
{
    const SProfilerNode& left = m_vNodes[static_cast<std::size_t>(m_SortDescending ? rightIndex : leftIndex)];
    const SProfilerNode& right = m_vNodes[static_cast<std::size_t>(m_SortDescending ? leftIndex : rightIndex)];
    switch (m_SortColumn)
    {
        case EColumn::NAME:
            return CProfiler::Get().GetName(left.m_NameId) < CProfiler::Get().GetName(right.m_NameId);
        case EColumn::CALLS:
            return left.m_CallCount < right.m_CallCount;
        case EColumn::SELF_PERCENT:
        case EColumn::SELF_MS:
            return left.m_SelfMs < right.m_SelfMs;
        default:
            return left.m_TotalMs < right.m_TotalMs;
    }
}

void CProfilerWindow::SortNodeIndices(std::vector<int>& vIndices) const
{
    std::ranges::stable_sort(vIndices,
                             [this](int left, int right)
                             {
                                 return IsNodeBefore(left, right);
                             });
}

void CProfilerWindow::SortNodes()
{
    for (SProfilerNode& node : m_vNodes)
    {
        SortNodeIndices(node.m_vChildren);
    }
}

void CProfilerWindow::DrawToolbar(CEditor& editor)
{
    const int position = GetShownPosition();
    const int frameCount = static_cast<int>(CProfiler::Get().GetFrames().size());
    const bool wasRecording = m_Recording;
    if (wasRecording)
    {
        CThemeManager::PushAccentButton();
    }
    const std::string recordLabel = std::string("     ") + lang.Word("animation_record") + "##Record";
    if (ImGui::Button(recordLabel.c_str()))
    {
        m_Recording = !m_Recording;
        FollowLastFrame();
    }
    if (wasRecording)
    {
        CThemeManager::PopVariant();
    }
    const ImVec2 buttonMin = ImGui::GetItemRectMin();
    const ImVec2 buttonMax = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(buttonMin.x + 14.0f, (buttonMin.y + buttonMax.y) * 0.5f), 5.0f,
                                                COLOR_RECORD);
    ImGui::SameLine();
    if (ImGui::Button(lang.Word("clear")))
    {
        CProfiler::Get().Clear();
        FollowLastFrame();
    }

    ImGui::SameLine(0.0f, 16.0f);
    ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
    ImGui::BeginDisabled(position <= 0);
    if (ImGui::ArrowButton("##PreviousFrame", ImGuiDir_Left))
    {
        SelectFrame(editor, position - 1);
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", lang.Word("profiler_previous_frame"));
    ImGui::SameLine(0.0f, 2.0f);
    ImGui::BeginDisabled(!m_HasSelection || position + 1 >= frameCount);
    if (ImGui::ArrowButton("##NextFrame", ImGuiDir_Right))
    {
        SelectFrame(editor, position + 1);
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", lang.Word("profiler_next_frame"));
    ImGui::PopItemFlag();
    ImGui::SameLine(0.0f, 2.0f);
    ImGui::BeginDisabled(!m_HasSelection);
    if (ImGui::Button(lang.Word("profiler_last_frame")))
    {
        FollowLastFrame();
    }
    ImGui::EndDisabled();

    if (m_vNodes.empty())
    {
        return;
    }
    ImGui::SameLine(0.0f, 16.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%s %llu   |   CPU: %.2f ms (%.0f FPS)", lang.Word("animation_frame"),
                static_cast<unsigned long long>(m_ShownFrame.m_Index), m_ShownFrame.m_DurationMs,
                GetFps(m_ShownFrame.m_DurationMs));
}

void CProfilerWindow::DrawCpuTab(CEditor& editor)
{
    const float chartHeight =
        std::clamp(m_ChartHeight, MIN_CHART_HEIGHT,
                   std::max(MIN_CHART_HEIGHT, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeight() * 3.0f));
    if (ImGui::BeginChild("##Legend", ImVec2(LEGEND_WIDTH, chartHeight)))
    {
        DrawLegend();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    DrawCpuChart(editor, ImVec2(std::max(1.0f, ImGui::GetContentRegionAvail().x), chartHeight));
    DrawSplitter();

    if (m_vNodes.empty())
    {
        ImGui::TextDisabled("%s", lang.Word("profiler_empty"));
        return;
    }
    DrawViewSelector();
    if (m_View == EView::TIMELINE)
    {
        DrawTimeline();
    }
    else
    {
        DrawHierarchy();
    }
}

void CProfilerWindow::DrawLegend()
{
    if (!ImGui::BeginTable("##LegendTable", 2, ImGuiTableFlags_SizingStretchSame))
    {
        return;
    }
    for (std::size_t i = 0; i < PROFILER_CATEGORY_COUNT; ++i)
    {
        ImGui::TableNextColumn();
        ImGui::PushID(static_cast<int>(i));
        const std::string label = lang.Word(CATEGORY_KEYS[i]);
        const ImVec2 start = ImGui::GetCursorPos();
        if (ImGui::Selectable("##Toggle", false, ImGuiSelectableFlags_AllowOverlap))
        {
            m_aCategoryVisible[i] = !m_aCategoryVisible[i];
        }
        ImGui::SetItemTooltip("%s: %.2f ms", label.c_str(), m_ShownFrame.m_aCategoryMs[i]);
        ImGui::SetCursorPos(start);
        DrawSwatch(CATEGORY_COLORS[i], m_aCategoryVisible[i]);
        if (m_aCategoryVisible[i])
        {
            ImGui::TextUnformatted(label.c_str());
        }
        else
        {
            ImGui::TextDisabled("%s", label.c_str());
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void CProfilerWindow::DrawSplitter()
{
    ImGui::InvisibleButton("##Splitter", ImVec2(-FLT_MIN, SPLITTER_HEIGHT));
    if (ImGui::IsItemHovered() || ImGui::IsItemActive())
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        ImGui::GetWindowDrawList()->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                  ImGui::GetColorU32(ImGuiCol_SeparatorHovered));
    }
    if (ImGui::IsItemActive())
    {
        m_ChartHeight = std::clamp(m_ChartHeight + ImGui::GetIO().MouseDelta.y, MIN_CHART_HEIGHT, MAX_CHART_HEIGHT);
    }
}

void CProfilerWindow::DrawViewSelector()
{
    const char* const apViews[] = { lang.Word("hierarchy"), lang.Word("profiler_timeline") };
    int view = static_cast<int>(m_View);
    ImGui::SetNextItemWidth(160.0f);
    if (ImGui::Combo("##View", &view, apViews, static_cast<int>(std::size(apViews))))
    {
        m_View = static_cast<EView>(view);
    }
    if (m_View == EView::HIERARCHY)
    {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(220.0f);
        ImGui::InputTextWithHint("##Search", lang.Word("search_hint"), m_aSearch.data(), m_aSearch.size());
    }
    if (m_ShownFrame.m_DroppedSampleCount > 0)
    {
        ImGui::SameLine();
        ImGui::TextDisabled(lang.Word("profiler_dropped"), m_ShownFrame.m_DroppedSampleCount);
    }
}

CProfilerWindow::SChart CProfilerWindow::BeginChart(CEditor& editor, const char* pId, const ImVec2& size)
{
    SChart chart;
    ImGui::InvisibleButton(pId, size);
    chart.m_Min = ImGui::GetItemRectMin();
    chart.m_Max = ImGui::GetItemRectMax();
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    pDraw->PushClipRect(chart.m_Min, chart.m_Max, true);
    pDraw->AddRectFilled(chart.m_Min, chart.m_Max, COLOR_SURFACE);

    const int frameCount = static_cast<int>(CProfiler::Get().GetFrames().size());
    if (frameCount == 0 || (!ImGui::IsItemHovered() && !ImGui::IsItemActive()))
    {
        return chart;
    }
    const float offset = (chart.m_Max.x - ImGui::GetIO().MousePos.x) / GetBarWidth(chart.m_Min, chart.m_Max);
    const int position = frameCount - 1 - static_cast<int>(std::floor(offset));
    if (ImGui::IsItemActive())
    {
        SelectFrame(editor, position);
    }
    if (position >= 0 && position < frameCount)
    {
        chart.m_HoveredFrame = position;
    }
    return chart;
}

void CProfilerWindow::EndChart(const SChart& chart) const
{
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    const float barWidth = GetBarWidth(chart.m_Min, chart.m_Max);
    const int frameCount = static_cast<int>(CProfiler::Get().GetFrames().size());
    const auto drawMarker = [&](int position, ImU32 color)
    {
        const float left = chart.m_Max.x - static_cast<float>(frameCount - position) * barWidth;
        pDraw->AddRectFilled(ImVec2(left, chart.m_Min.y), ImVec2(left + std::max(2.0f, barWidth), chart.m_Max.y),
                             color);
    };
    if (m_HasSelection && frameCount > 0)
    {
        drawMarker(GetShownPosition(), COLOR_SELECTED_FRAME);
    }
    if (chart.m_HoveredFrame >= 0)
    {
        drawMarker(chart.m_HoveredFrame, COLOR_HOVERED_FRAME);
    }
    pDraw->PopClipRect();
}

float CProfilerWindow::GetCpuScale() const
{
    std::vector<float> vTimes;
    for (const SProfilerFrame& frame : CProfiler::Get().GetFrames())
    {
        float visibleMs = 0.0f;
        for (std::size_t i = 0; i < PROFILER_CATEGORY_COUNT; ++i)
        {
            visibleMs += m_aCategoryVisible[i] ? frame.m_aCategoryMs[i] : 0.0f;
        }
        vTimes.push_back(visibleMs);
    }
    if (vTimes.empty())
    {
        return 1.0f;
    }
    const auto percentile =
        vTimes.begin() + static_cast<std::ptrdiff_t>(static_cast<float>(vTimes.size() - 1) * SCALE_PERCENTILE);
    std::ranges::nth_element(vTimes, percentile);
    return std::max(0.1f, *percentile * 1.5f);
}

void CProfilerWindow::DrawCpuChart(CEditor& editor, const ImVec2& size)
{
    const SChart chart = BeginChart(editor, "##CpuChart", size);
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    const std::deque<SProfilerFrame>& frames = CProfiler::Get().GetFrames();
    const float scaleMs = GetCpuScale();
    const float pixelsPerMs = size.y / scaleMs;
    const float barWidth = GetBarWidth(chart.m_Min, chart.m_Max);
    float left = chart.m_Max.x - static_cast<float>(frames.size()) * barWidth;
    for (const SProfilerFrame& frame : frames)
    {
        float bottom = chart.m_Max.y;
        for (std::size_t i = 0; i < PROFILER_CATEGORY_COUNT; ++i)
        {
            const float height = m_aCategoryVisible[i] ? frame.m_aCategoryMs[i] * pixelsPerMs : 0.0f;
            if (height <= 0.0f)
            {
                continue;
            }
            const float top = std::max(chart.m_Min.y, bottom - height);
            pDraw->AddRectFilled(ImVec2(left, top), ImVec2(left + barWidth, bottom), CATEGORY_COLORS[i]);
            bottom = top;
        }
        left += barWidth;
    }

    float previousY = -FLT_MAX;
    for (const int fps : { 1, 5, 15, 30, 60, 120, 250, 500, 1000, 2000, 5000 })
    {
        const float lineMs = 1000.0f / static_cast<float>(fps);
        const float lineY = std::floor(chart.m_Max.y - lineMs * pixelsPerMs);
        if (lineY < chart.m_Min.y + 2.0f || lineY > chart.m_Max.y - GRID_LABEL_SPACING ||
            lineY - previousY < GRID_LABEL_SPACING)
        {
            continue;
        }
        previousY = lineY;
        std::array<char, 48> aLabel = {};
        std::snprintf(aLabel.data(), aLabel.size(), "%.3g ms (%d FPS)", lineMs, fps);
        pDraw->AddLine(ImVec2(chart.m_Min.x, lineY), ImVec2(chart.m_Max.x, lineY), COLOR_GRID);
        DrawChartLabel(ImVec2(chart.m_Min.x + 5.0f, lineY + 1.0f), COLOR_INK_SECONDARY, aLabel.data());
    }
    EndChart(chart);
    if (chart.m_HoveredFrame >= 0)
    {
        DrawCpuTooltip(frames[static_cast<std::size_t>(chart.m_HoveredFrame)]);
    }
}

void CProfilerWindow::DrawCpuTooltip(const SProfilerFrame& frame) const
{
    if (!ImGui::BeginTooltip())
    {
        return;
    }
    ImGui::Text("%s %llu: %.2f ms (%.0f FPS)", lang.Word("animation_frame"),
                static_cast<unsigned long long>(frame.m_Index), frame.m_DurationMs, GetFps(frame.m_DurationMs));
    ImGui::Separator();
    if (ImGui::BeginTable("##Categories", 2))
    {
        for (std::size_t i = 0; i < PROFILER_CATEGORY_COUNT; ++i)
        {
            ImGui::TableNextColumn();
            DrawSwatch(CATEGORY_COLORS[i], m_aCategoryVisible[i]);
            ImGui::TextUnformatted(lang.Word(CATEGORY_KEYS[i]));
            ImGui::TableNextColumn();
            ImGui::Text("%.2f ms", frame.m_aCategoryMs[i]);
        }
        ImGui::EndTable();
    }
    ImGui::EndTooltip();
}

void CProfilerWindow::DrawCounterChart(CEditor& editor, const char* pLabel, const char* pFormat, FCounterValue pfnValue)
{
    const SChart chart =
        BeginChart(editor, pLabel, ImVec2(std::max(1.0f, ImGui::GetContentRegionAvail().x), COUNTER_CHART_HEIGHT));
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    const std::deque<SProfilerFrame>& frames = CProfiler::Get().GetFrames();
    float maximum = 0.0f;
    for (const SProfilerFrame& frame : frames)
    {
        maximum = std::max(maximum, pfnValue(frame.m_Counters));
    }
    const float pixelsPerUnit = COUNTER_CHART_HEIGHT * 0.7f / std::max(maximum, FLT_MIN);
    const float barWidth = GetBarWidth(chart.m_Min, chart.m_Max);
    std::vector<ImVec2> vPoints;
    vPoints.reserve(frames.size());
    float x = chart.m_Max.x - static_cast<float>(frames.size()) * barWidth;
    for (const SProfilerFrame& frame : frames)
    {
        const float y = chart.m_Max.y - 1.0f - pfnValue(frame.m_Counters) * pixelsPerUnit;
        pDraw->AddRectFilled(ImVec2(x, y), ImVec2(x + barWidth, chart.m_Max.y), COLOR_LINE_FILL);
        vPoints.emplace_back(x + barWidth * 0.5f, y);
        x += barWidth;
    }
    pDraw->AddPolyline(vPoints.data(), static_cast<int>(vPoints.size()), COLOR_LINE, 2.0f);

    const SProfilerFrame& shown =
        chart.m_HoveredFrame >= 0 ? frames[static_cast<std::size_t>(chart.m_HoveredFrame)] : m_ShownFrame;
    std::array<char, 64> aValue = {};
    std::snprintf(aValue.data(), aValue.size(), pFormat, pfnValue(shown.m_Counters));
    const std::string text = std::string(pLabel) + ": " + aValue.data();
    EndChart(chart);
    DrawChartLabel(ImVec2(chart.m_Min.x + 5.0f, chart.m_Min.y + 3.0f), COLOR_INK, text.c_str());
}

void CProfilerWindow::DrawRenderingTab(CEditor& editor)
{
    DrawCounterChart(editor, lang.Word("draw_calls"), "%.0f",
                     [](const SProfilerCounters& counters)
                     {
                         return static_cast<float>(counters.m_DrawCalls);
                     });
    DrawCounterChart(editor, lang.Word("triangles"), "%.0f",
                     [](const SProfilerCounters& counters)
                     {
                         return static_cast<float>(counters.m_TriangleCount);
                     });
    const SProfilerCounters& counters = m_ShownFrame.m_Counters;
    const int meshCount = counters.m_VisibleMeshCount + counters.m_CulledMeshCount;
    ImGui::Text("%s: %d   |   %s: %d   |   %s: %d", lang.Word("entities"), counters.m_EntityCount, lang.Word("meshes"),
                counters.m_VisibleMeshCount, lang.Word("lights"), counters.m_ActiveLightCount);
    if (ImGui::Checkbox(lang.Word("frustum_culling"), &editor.m_Preferences.m_FrustumCullingEnabled))
    {
        editor.RequestSceneRedraw();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("|   %s: %d / %d (%.0f%%)   |   %s: %d", lang.Word("culled_meshes"), counters.m_CulledMeshCount,
                        meshCount,
                        GetPercent(static_cast<float>(counters.m_CulledMeshCount), static_cast<float>(meshCount)),
                        lang.Word("culled_triangles"), counters.m_CulledTriangleCount);
    ImGui::Text("%s: %s   |   %s: %s", lang.Word("renderer_backend"),
                m_BackendName.empty() ? "-" : m_BackendName.c_str(), lang.Word("gpu_adapter"),
                m_GpuName.empty() ? "-" : m_GpuName.c_str());
}

void CProfilerWindow::DrawMemoryTab(CEditor& editor)
{
    const SProfilerCounters& counters = m_ShownFrame.m_Counters;
    DrawCounterChart(editor, lang.Word("process_ram"), "%.1f MB",
                     [](const SProfilerCounters& frameCounters)
                     {
                         return frameCounters.m_RamUsedMb;
                     });
    if (counters.m_VramBudgetMb > 0.0f)
    {
        DrawCounterChart(editor, lang.Word("gpu_vram"), "%.1f MB",
                         [](const SProfilerCounters& frameCounters)
                         {
                             return frameCounters.m_VramUsedMb;
                         });
    }
    ImGui::Text("%s: %.1f MB   |   %s: %.1f MB   |   %s: %.1f MB", lang.Word("process_ram"), counters.m_RamUsedMb,
                lang.Word("peak_ram"), counters.m_RamPeakMb, lang.Word("private_memory"), counters.m_RamPrivateMb);
    if (counters.m_VramBudgetMb > 0.0f)
    {
        ImGui::Text("%s: %.1f / %.0f MB (%.1f%%)", lang.Word("gpu_vram"), counters.m_VramUsedMb,
                    counters.m_VramBudgetMb, GetPercent(counters.m_VramUsedMb, counters.m_VramBudgetMb));
    }
}

void CProfilerWindow::DrawThreadsTab(const CEditor& editor)
{
    const std::vector<SThreadUsageSnapshot> vThreads = editor.m_CpuTaskPool.GetThreadUsageSnapshot();
    ImGui::Text(lang.Word("ctaskpool_threads_n_tracked_threads"), vThreads.size());
    for (const SThreadUsageSnapshot& thread : vThreads)
    {
        const float fraction = std::clamp(thread.m_UtilizationPercent / 100.0f, 0.0f, 1.0f);
        std::array<char, 256> aOverlay = {};
        std::snprintf(aOverlay.data(), aOverlay.size(), "%s: %.1f%% (%s)", thread.m_Name.c_str(),
                      thread.m_UtilizationPercent, thread.m_CurrentTask.c_str());
        ImGui::ProgressBar(fraction, ImVec2(-FLT_MIN, 18.0f), aOverlay.data());
    }
}

void CProfilerWindow::DrawHierarchy()
{
    constexpr ImGuiTableFlags TABLE_FLAGS = ImGuiTableFlags_Sortable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
        ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_Resizable;
    if (!ImGui::BeginTable("##Samples", static_cast<int>(EColumn::COUNT), TABLE_FLAGS, ImGui::GetContentRegionAvail()))
    {
        return;
    }
    constexpr ImGuiTableColumnFlags NUMBER_FLAGS =
        ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_PreferSortDescending;
    const std::string totalPercent = std::string(lang.Word("profiler_total")) + " %";
    const std::string selfPercent = std::string(lang.Word("profiler_self")) + " %";
    const std::string selfTime = std::string(lang.Word("profiler_self")) + " (ms)";
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn(lang.Word("name"), ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn(totalPercent.c_str(), NUMBER_FLAGS, 80.0f);
    ImGui::TableSetupColumn(selfPercent.c_str(), NUMBER_FLAGS, 80.0f);
    ImGui::TableSetupColumn(lang.Word("profiler_calls"), NUMBER_FLAGS, 80.0f);
    ImGui::TableSetupColumn(lang.Word("time_ms"), NUMBER_FLAGS | ImGuiTableColumnFlags_DefaultSort, 90.0f);
    ImGui::TableSetupColumn(selfTime.c_str(), NUMBER_FLAGS, 90.0f);
    ImGui::TableHeadersRow();
    if (ImGuiTableSortSpecs* pSort = ImGui::TableGetSortSpecs(); pSort && pSort->SpecsDirty)
    {
        if (pSort->SpecsCount > 0)
        {
            m_SortColumn = static_cast<EColumn>(pSort->Specs[0].ColumnIndex);
            m_SortDescending = pSort->Specs[0].SortDirection == ImGuiSortDirection_Descending;
        }
        SortNodes();
        pSort->SpecsDirty = false;
    }

    if (m_aSearch[0] != '\0')
    {
        DrawHierarchySearch();
    }
    else
    {
        for (const int childIndex : m_vNodes[0].m_vChildren)
        {
            DrawHierarchyNode(childIndex);
        }
    }
    ImGui::EndTable();
}

void CProfilerWindow::DrawHierarchyNode(int nodeIndex)
{
    const SProfilerNode& node = m_vNodes[static_cast<std::size_t>(nodeIndex)];
    ImGuiTreeNodeFlags flags =
        ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick;
    if (node.m_vChildren.empty())
    {
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_Bullet;
    }
    if (node.m_Parent == 0)
    {
        flags |= ImGuiTreeNodeFlags_DefaultOpen;
    }
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    const std::string& name = CProfiler::Get().GetName(node.m_NameId);
    ImGui::PushID(static_cast<int>(node.m_NameId));
    const bool opened = ImGui::TreeNodeEx("##Node", flags, "%s", name.c_str());
    DrawNodeColumns(node);
    if (opened)
    {
        for (const int childIndex : node.m_vChildren)
        {
            DrawHierarchyNode(childIndex);
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void CProfilerWindow::DrawHierarchySearch()
{
    std::vector<int> vMatches;
    std::vector<int> vPending(m_vNodes[0].m_vChildren.rbegin(), m_vNodes[0].m_vChildren.rend());
    while (!vPending.empty())
    {
        const int nodeIndex = vPending.back();
        vPending.pop_back();
        const SProfilerNode& node = m_vNodes[static_cast<std::size_t>(nodeIndex)];
        const std::string& name = CProfiler::Get().GetName(node.m_NameId);
        if (ImStristr(name.c_str(), nullptr, m_aSearch.data(), nullptr))
        {
            vMatches.push_back(nodeIndex);
        }
        vPending.insert(vPending.end(), node.m_vChildren.rbegin(), node.m_vChildren.rend());
    }
    SortNodeIndices(vMatches);
    for (const int nodeIndex : vMatches)
    {
        const SProfilerNode& node = m_vNodes[static_cast<std::size_t>(nodeIndex)];
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::PushID(nodeIndex);
        ImGui::Selectable(CProfiler::Get().GetName(node.m_NameId).c_str(), false, ImGuiSelectableFlags_SpanAllColumns);
        if (node.m_Parent > 0)
        {
            const std::uint32_t parentName = m_vNodes[static_cast<std::size_t>(node.m_Parent)].m_NameId;
            ImGui::SetItemTooltip("%s", CProfiler::Get().GetName(parentName).c_str());
        }
        DrawNodeColumns(node);
        ImGui::PopID();
    }
}

void CProfilerWindow::DrawNodeColumns(const SProfilerNode& node) const
{
    const float frameMs = m_ShownFrame.m_DurationMs;
    ImGui::TableNextColumn();
    ImGui::Text("%.1f", GetPercent(node.m_TotalMs, frameMs));
    ImGui::TableNextColumn();
    ImGui::Text("%.1f", GetPercent(node.m_SelfMs, frameMs));
    ImGui::TableNextColumn();
    ImGui::Text("%d", node.m_CallCount);
    ImGui::TableNextColumn();
    ImGui::Text("%.3f", node.m_TotalMs);
    ImGui::TableNextColumn();
    ImGui::Text("%.3f", node.m_SelfMs);
}

void CProfilerWindow::HandleTimelineInput(float left, float width)
{
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
    const ImGuiIO& io = ImGui::GetIO();
    const float frameMs = m_ShownFrame.m_DurationMs;
    if (ImGui::IsItemHovered() && io.MouseWheel != 0.0f)
    {
        const float anchor = (io.MousePos.x - left) / width;
        const float anchorMs = m_TimelineStart + anchor * m_TimelineSpan;
        m_TimelineSpan = std::max(MIN_TIMELINE_SPAN, m_TimelineSpan * std::pow(0.8f, io.MouseWheel));
        m_TimelineStart = anchorMs - anchor * m_TimelineSpan;
    }
    if (ImGui::IsItemActive())
    {
        m_TimelineStart -= io.MouseDelta.x / width * m_TimelineSpan;
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        m_TimelineSpan = frameMs;
    }
    m_TimelineSpan = std::min(m_TimelineSpan, frameMs);
    m_TimelineStart = std::clamp(m_TimelineStart, 0.0f, frameMs - m_TimelineSpan);
}

void CProfilerWindow::DrawTimelineRuler(const ImVec2& position, float width, float height) const
{
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    const float pixelsPerMs = width / m_TimelineSpan;
    const float stepMs = GetTickStep(TIMELINE_TICK_SPACING / pixelsPerMs);
    const int firstTick = static_cast<int>(std::ceil(m_TimelineStart / stepMs));
    const int lastTick = static_cast<int>(std::floor((m_TimelineStart + m_TimelineSpan) / stepMs));
    for (int tick = firstTick; tick <= lastTick; ++tick)
    {
        const float tickMs = static_cast<float>(tick) * stepMs;
        const float x = std::floor(position.x + (tickMs - m_TimelineStart) * pixelsPerMs);
        std::array<char, 32> aLabel = {};
        std::snprintf(aLabel.data(), aLabel.size(), "%.4g ms", tickMs);
        pDraw->AddLine(ImVec2(x, position.y), ImVec2(x, position.y + height), COLOR_GRID);
        pDraw->AddText(ImVec2(x + 4.0f, position.y + 2.0f), COLOR_INK_SECONDARY, aLabel.data());
    }
}

void CProfilerWindow::DrawTimeline()
{
    const float frameMs = m_ShownFrame.m_DurationMs;
    if (frameMs <= 0.0f || !ImGui::BeginChild("##Timeline"))
    {
        if (frameMs > 0.0f)
        {
            ImGui::EndChild();
        }
        return;
    }
    if (m_TimelineSpan <= 0.0f)
    {
        m_TimelineSpan = frameMs;
    }
    std::vector<int> vDepths(m_ShownFrame.m_vSamples.size(), 0);
    int rowCount = 1;
    for (std::size_t i = 0; i < vDepths.size(); ++i)
    {
        const int parent = m_ShownFrame.m_vSamples[i].m_Parent;
        vDepths[i] = parent < 0 ? 0 : vDepths[static_cast<std::size_t>(parent)] + 1;
        rowCount = std::max(rowCount, vDepths[i] + 1);
    }
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float width = std::max(1.0f, available.x);
    const float height =
        std::max(available.y, TIMELINE_RULER_HEIGHT + static_cast<float>(rowCount) * TIMELINE_ROW_HEIGHT);
    ImGui::InvisibleButton("##TimelineArea", ImVec2(width, height));
    const ImVec2 origin = ImGui::GetItemRectMin();
    HandleTimelineInput(origin.x, width);

    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    const ImVec2 areaMax(origin.x + width, origin.y + height);
    pDraw->PushClipRect(origin, areaMax, true);
    pDraw->AddRectFilled(origin, areaMax, COLOR_SURFACE);
    DrawTimelineRuler(origin, width, height);
    const float pixelsPerMs = width / m_TimelineSpan;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool hovered = ImGui::IsItemHovered();
    std::vector<float> vRowEnds(static_cast<std::size_t>(rowCount), -FLT_MAX);
    int hoveredSample = -1;
    for (std::size_t i = 0; i < vDepths.size(); ++i)
    {
        const SProfilerRecord& sample = m_ShownFrame.m_vSamples[i];
        const float left = origin.x + (sample.m_StartMs - m_TimelineStart) * pixelsPerMs;
        const float right = std::max(left + 1.0f, left + sample.m_DurationMs * pixelsPerMs);
        float& rowEnd = vRowEnds[static_cast<std::size_t>(vDepths[i])];
        if (right < origin.x || left > areaMax.x || right < rowEnd + 0.5f)
        {
            continue;
        }
        rowEnd = right;
        const float top = origin.y + TIMELINE_RULER_HEIGHT + static_cast<float>(vDepths[i]) * TIMELINE_ROW_HEIGHT;
        const float gap = right - left > 3.0f ? 1.0f : 0.0f;
        const ImVec2 barMin(left, top);
        const ImVec2 barMax(right - gap, top + TIMELINE_ROW_HEIGHT - 1.0f);
        pDraw->AddRectFilled(barMin, barMax, GetCategoryColor(sample.m_Category));
        if (hovered && mouse.x >= left && mouse.x < right && mouse.y >= top && mouse.y < barMax.y)
        {
            hoveredSample = static_cast<int>(i);
            pDraw->AddRect(barMin, barMax, COLOR_INK);
        }
        const float textLeft = std::max(left, origin.x) + 4.0f;
        if (barMax.x - textLeft > 20.0f)
        {
            const std::string& name = CProfiler::Get().GetName(sample.m_NameId);
            const ImVec4 textClip(textLeft, barMin.y, barMax.x - 2.0f, barMax.y);
            pDraw->AddText(nullptr, 0.0f, ImVec2(textLeft, top + 1.0f), IM_COL32_WHITE, name.c_str(), nullptr, 0.0f,
                           &textClip);
        }
    }
    pDraw->PopClipRect();
    if (hoveredSample >= 0)
    {
        const SProfilerRecord& sample = m_ShownFrame.m_vSamples[static_cast<std::size_t>(hoveredSample)];
        ImGui::SetTooltip("%s\n%.3f ms (%.1f%%)", CProfiler::Get().GetName(sample.m_NameId).c_str(),
                          sample.m_DurationMs, GetPercent(sample.m_DurationMs, frameMs));
    }
    ImGui::EndChild();
}
