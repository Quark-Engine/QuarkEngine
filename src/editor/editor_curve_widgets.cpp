#include "editor/editor_curve_widgets.h"

#include "imgui.h"
#include "language_manager.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace
{
    constexpr float HANDLE_RADIUS = 5.0f;
    constexpr float PICK_RADIUS = 9.0f;
    constexpr float CURVE_HEIGHT = 90.0f;
    constexpr int SMOOTH_SAMPLE_COUNT = 16;
    constexpr ImU32 FRAME_COLOR = IM_COL32(90, 96, 110, 255);
    constexpr ImU32 HANDLE_COLOR = IM_COL32(200, 206, 216, 255);
    constexpr ImU32 SELECTED_COLOR = IM_COL32(255, 190, 70, 255);
    constexpr ImU32 CURVE_COLOR = IM_COL32(110, 200, 120, 255);

    struct SCurvePreset
    {
        const char* m_pName;
        std::vector<quark::SParticleCurveKey> m_vKeys;
    };

    ImU32 ToImColor(const Color& color)
    {
        return IM_COL32(color.r, color.g, color.b, color.a);
    }

    unsigned char ToByte(float channel)
    {
        return static_cast<unsigned char>(std::clamp(std::lround(channel * 255.0f), 0l, 255l));
    }

    template <typename TKey> float ClampKeyTime(const std::vector<TKey>& vKeys, int index, float time)
    {
        const size_t position = static_cast<size_t>(index);
        const float minTime = index > 0 ? vKeys[position - 1].m_Time : 0.0f;
        const float maxTime = position + 1 < vKeys.size() ? vKeys[position + 1].m_Time : 1.0f;
        return std::clamp(time, minTime, maxTime);
    }

    template <typename TKey> int InsertKey(std::vector<TKey>& vKeys, const TKey& key)
    {
        const auto position = std::upper_bound(vKeys.begin(), vKeys.end(), key.m_Time,
                                               [](float time, const TKey& other)
                                               {
                                                   return time < other.m_Time;
                                               });
        return static_cast<int>(vKeys.insert(position, key) - vKeys.begin());
    }

    template <typename TKey> bool CanAddKey(const std::vector<TKey>& vKeys)
    {
        return vKeys.size() < static_cast<size_t>(quark::particles::MAX_KEY_COUNT);
    }

    void DrawGradientBar(const std::vector<quark::SParticleColorKey>& vKeys, const ImVec2& min, const ImVec2& max)
    {
        constexpr float CHECKER_SIZE = 6.0f;
        ImDrawList* pDrawList = ImGui::GetWindowDrawList();
        pDrawList->PushClipRect(min, max, true);
        pDrawList->AddRectFilled(min, max, IM_COL32(120, 120, 120, 255));
        for (int row = 0; min.y + static_cast<float>(row) * CHECKER_SIZE < max.y; ++row)
        {
            for (int column = row % 2; min.x + static_cast<float>(column) * CHECKER_SIZE < max.x; column += 2)
            {
                const ImVec2 cell(min.x + static_cast<float>(column) * CHECKER_SIZE,
                                  min.y + static_cast<float>(row) * CHECKER_SIZE);
                pDrawList->AddRectFilled(cell, ImVec2(cell.x + CHECKER_SIZE, cell.y + CHECKER_SIZE),
                                         IM_COL32(80, 80, 80, 255));
            }
        }
        const float width = max.x - min.x;
        const auto fill = [&](float from, float to, const Color& left, const Color& right)
        {
            if (to > from)
            {
                const ImU32 leftColor = ToImColor(left);
                const ImU32 rightColor = ToImColor(right);
                pDrawList->AddRectFilledMultiColor(ImVec2(min.x + width * from, min.y),
                                                   ImVec2(min.x + width * to, max.y), leftColor, rightColor, rightColor,
                                                   leftColor);
            }
        };
        fill(0.0f, vKeys.front().m_Time, vKeys.front().m_Color, vKeys.front().m_Color);
        for (size_t i = 1; i < vKeys.size(); ++i)
        {
            fill(vKeys[i - 1].m_Time, vKeys[i].m_Time, vKeys[i - 1].m_Color, vKeys[i].m_Color);
        }
        fill(vKeys.back().m_Time, 1.0f, vKeys.back().m_Color, vKeys.back().m_Color);
        pDrawList->PopClipRect();
        pDrawList->AddRect(min, max, FRAME_COLOR);
    }

    void EditSelectedColorKey(SCurveWidgetResult& result, int& selected)
    {
        quark::SParticleColorKey& key = result.m_vColorKeys[static_cast<size_t>(selected)];
        const ImGuiStyle& style = ImGui::GetStyle();
        const float removeWidth =
            ImGui::CalcTextSize(CLanguageManager::Get().Word("remove")).x + style.FramePadding.x * 2.0f;
        const float timeWidth = ImGui::GetFontSize() * 4.0f;
        const float colorWidth = std::max(
            24.0f, ImGui::GetContentRegionAvail().x - removeWidth - timeWidth - style.ItemInnerSpacing.x * 2.0f);
        const ImVec4 swatch(key.m_Color.r / 255.0f, key.m_Color.g / 255.0f, key.m_Color.b / 255.0f,
                            key.m_Color.a / 255.0f);
        if (ImGui::ColorButton("##key_color", swatch, ImGuiColorEditFlags_AlphaPreviewHalf,
                               ImVec2(colorWidth, ImGui::GetFrameHeight())))
        {
            ImGui::OpenPopup("##key_picker");
            result.m_Started = true;
        }
        if (ImGui::BeginPopup("##key_picker"))
        {
            float aRgba[4] = { swatch.x, swatch.y, swatch.z, swatch.w };
            if (ImGui::ColorPicker4("##key_picker4", aRgba,
                                    ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf))
            {
                key.m_Color = { ToByte(aRgba[0]), ToByte(aRgba[1]), ToByte(aRgba[2]), ToByte(aRgba[3]) };
                result.m_Changed = true;
            }
            ImGui::EndPopup();
        }
        ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
        ImGui::SetNextItemWidth(timeWidth);
        float percent = key.m_Time * 100.0f;
        if (ImGui::DragFloat("##key_time", &percent, 0.5f, 0.0f, 100.0f, "%.0f%%"))
        {
            key.m_Time = ClampKeyTime(result.m_vColorKeys, selected, percent * 0.01f);
            result.m_Changed = true;
        }
        result.m_Started |= ImGui::IsItemActivated();
        ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
        ImGui::BeginDisabled(result.m_vColorKeys.size() <= 1);
        if (ImGui::Button(CLanguageManager::Get().Word("remove")))
        {
            result.m_vColorKeys.erase(result.m_vColorKeys.begin() + selected);
            selected = std::max(0, selected - 1);
            result.m_Started = true;
            result.m_Changed = true;
        }
        ImGui::EndDisabled();
    }

    void DrawCurvePresets(SCurveWidgetResult& result)
    {
        const std::array<SCurvePreset, 4> aPresets = { {
            { CLanguageManager::Get().Word("constant"), { { 0.0f, 1.0f }, { 1.0f, 1.0f } } },
            { CLanguageManager::Get().Word("grow"), { { 0.0f, 0.0f }, { 1.0f, 1.0f } } },
            { CLanguageManager::Get().Word("shrink"), { { 0.0f, 1.0f }, { 1.0f, 0.0f } } },
            { CLanguageManager::Get().Word("grow_and_shrink"), { { 0.0f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.0f } } },
        } };
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##presets", CLanguageManager::Get().Word("presets")))
        {
            for (const SCurvePreset& preset : aPresets)
            {
                if (ImGui::Selectable(preset.m_pName))
                {
                    result.m_vCurveKeys = preset.m_vKeys;
                    result.m_Started = true;
                    result.m_Changed = true;
                }
            }
            ImGui::EndCombo();
        }
    }
} // anonymous

SCurveWidgetResult CCurveWidgets::EditGradient(const char* pId, const std::vector<quark::SParticleColorKey>& vKeys)
{
    SCurveWidgetResult result;
    result.m_vColorKeys = vKeys;
    if (result.m_vColorKeys.empty())
    {
        result.m_vColorKeys.emplace_back();
    }
    ImGui::PushID(pId);
    ImGuiStorage* pStorage = ImGui::GetStateStorage();
    const ImGuiID selectedId = ImGui::GetID("selected");
    int selected = std::clamp(pStorage->GetInt(selectedId, 0), 0, static_cast<int>(result.m_vColorKeys.size()) - 1);

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float barHeight = ImGui::GetFrameHeight();
    const ImVec2 barMin(origin.x + HANDLE_RADIUS, origin.y);
    const ImVec2 barMax(origin.x + std::max(40.0f, ImGui::GetContentRegionAvail().x) - HANDLE_RADIUS,
                        origin.y + barHeight);
    const float width = barMax.x - barMin.x;
    ImGui::InvisibleButton("##bar", ImVec2(width + HANDLE_RADIUS * 2.0f, barHeight + HANDLE_RADIUS * 2.0f + 4.0f));
    const float mouseTime = std::clamp((ImGui::GetIO().MousePos.x - barMin.x) / width, 0.0f, 1.0f);
    if (ImGui::IsItemActivated())
    {
        int picked = -1;
        float nearest = PICK_RADIUS;
        for (size_t i = 0; i < result.m_vColorKeys.size(); ++i)
        {
            const float distance = std::fabs(result.m_vColorKeys[i].m_Time - mouseTime) * width;
            if (distance < nearest)
            {
                nearest = distance;
                picked = static_cast<int>(i);
            }
        }
        result.m_Started = true;
        if (picked < 0 && CanAddKey(result.m_vColorKeys))
        {
            picked = InsertKey(result.m_vColorKeys,
                               quark::SParticleColorKey{
                                   mouseTime, quark::particles::EvaluateGradient(result.m_vColorKeys, mouseTime) });
            result.m_Changed = true;
        }
        selected = picked >= 0 ? picked : selected;
    }
    else if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
    {
        const float time = ClampKeyTime(result.m_vColorKeys, selected, mouseTime);
        result.m_Changed = result.m_vColorKeys[static_cast<size_t>(selected)].m_Time != time;
        result.m_vColorKeys[static_cast<size_t>(selected)].m_Time = time;
    }
    ImGui::SetItemTooltip("%s", CLanguageManager::Get().Word("click_to_add_a_color_drag_a_marker_to_mo"));

    DrawGradientBar(result.m_vColorKeys, barMin, barMax);
    ImDrawList* pDrawList = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < result.m_vColorKeys.size(); ++i)
    {
        const ImVec2 tip(barMin.x + width * result.m_vColorKeys[i].m_Time, barMax.y + 2.0f);
        pDrawList->AddTriangleFilled(tip, ImVec2(tip.x + HANDLE_RADIUS, tip.y + HANDLE_RADIUS * 2.0f),
                                     ImVec2(tip.x - HANDLE_RADIUS, tip.y + HANDLE_RADIUS * 2.0f),
                                     static_cast<int>(i) == selected ? SELECTED_COLOR : HANDLE_COLOR);
    }
    EditSelectedColorKey(result, selected);
    pStorage->SetInt(selectedId, selected);
    ImGui::PopID();
    return result;
}

SCurveWidgetResult CCurveWidgets::EditCurve(const char* pId, const quark::SParticleCurve& curve)
{
    SCurveWidgetResult result;
    result.m_vCurveKeys = curve.m_vKeys;
    if (result.m_vCurveKeys.empty())
    {
        result.m_vCurveKeys.emplace_back();
    }
    ImGui::PushID(pId);
    ImGuiStorage* pStorage = ImGui::GetStateStorage();
    const ImGuiID draggedId = ImGui::GetID("dragged");
    int dragged = pStorage->GetInt(draggedId, -1);

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 size(std::max(40.0f, ImGui::GetContentRegionAvail().x), CURVE_HEIGHT);
    const ImVec2 plotMin(origin.x + HANDLE_RADIUS, origin.y + HANDLE_RADIUS);
    const ImVec2 plotSize(size.x - HANDLE_RADIUS * 2.0f, size.y - HANDLE_RADIUS * 2.0f);
    const auto toScreen = [&](const quark::SParticleCurveKey& key)
    {
        return ImVec2(plotMin.x + plotSize.x * key.m_Time, plotMin.y + plotSize.y * (1.0f - key.m_Value));
    };
    ImGui::InvisibleButton("##plot", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const quark::SParticleCurveKey mouseKey = { std::clamp((mouse.x - plotMin.x) / plotSize.x, 0.0f, 1.0f),
                                                std::clamp(1.0f - (mouse.y - plotMin.y) / plotSize.y, 0.0f, 1.0f) };
    int hovered = -1;
    if (ImGui::IsItemHovered())
    {
        float nearest = PICK_RADIUS;
        for (size_t i = 0; i < result.m_vCurveKeys.size(); ++i)
        {
            const ImVec2 point = toScreen(result.m_vCurveKeys[i]);
            const float distance = std::hypot(point.x - mouse.x, point.y - mouse.y);
            if (distance < nearest)
            {
                nearest = distance;
                hovered = static_cast<int>(i);
            }
        }
    }
    if (ImGui::IsItemActivated())
    {
        result.m_Started = true;
        dragged = -1;
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        {
            if (hovered >= 0 && result.m_vCurveKeys.size() > 1)
            {
                result.m_vCurveKeys.erase(result.m_vCurveKeys.begin() + hovered);
                hovered = -1;
                result.m_Changed = true;
            }
        }
        else
        {
            dragged = hovered;
            if (dragged < 0 && CanAddKey(result.m_vCurveKeys))
            {
                dragged = InsertKey(result.m_vCurveKeys, mouseKey);
                result.m_Changed = true;
            }
        }
    }
    else if (!ImGui::IsItemActive())
    {
        dragged = -1;
    }
    else if (dragged >= 0 && dragged < static_cast<int>(result.m_vCurveKeys.size()) &&
             ImGui::IsMouseDragging(ImGuiMouseButton_Left))
    {
        quark::SParticleCurveKey& key = result.m_vCurveKeys[static_cast<size_t>(dragged)];
        const float time = ClampKeyTime(result.m_vCurveKeys, dragged, mouseKey.m_Time);
        result.m_Changed = key.m_Time != time || key.m_Value != mouseKey.m_Value;
        key = { time, mouseKey.m_Value };
    }
    ImGui::SetItemTooltip("%s", CLanguageManager::Get().Word("click_to_add_a_point_drag_to_move_it_rig"));

    ImDrawList* pDrawList = ImGui::GetWindowDrawList();
    pDrawList->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), ImGui::GetColorU32(ImGuiCol_FrameBg),
                             ImGui::GetStyle().FrameRounding);
    const float middleY = plotMin.y + plotSize.y * 0.5f;
    pDrawList->AddLine(ImVec2(plotMin.x, middleY), ImVec2(plotMin.x + plotSize.x, middleY), IM_COL32(90, 96, 110, 90));
    std::vector<ImVec2> vPoints;
    vPoints.push_back(toScreen({ 0.0f, result.m_vCurveKeys.front().m_Value }));
    const quark::SParticleCurve shape{ result.m_vCurveKeys, 1.0f, curve.m_Smooth };
    const int sampleCount = curve.m_Smooth ? SMOOTH_SAMPLE_COUNT : 1;
    for (size_t i = 0; i < shape.m_vKeys.size(); ++i)
    {
        const quark::SParticleCurveKey& key = shape.m_vKeys[i];
        const float previousTime = i > 0 ? shape.m_vKeys[i - 1].m_Time : key.m_Time;
        for (int sample = 1; i > 0 && sample < sampleCount; ++sample)
        {
            const float time = previousTime +
                (key.m_Time - previousTime) * static_cast<float>(sample) / static_cast<float>(sampleCount);
            vPoints.push_back(toScreen({ time, shape.Evaluate(time) }));
        }
        vPoints.push_back(toScreen(key));
    }
    vPoints.push_back(toScreen({ 1.0f, result.m_vCurveKeys.back().m_Value }));
    for (size_t i = 1; i < vPoints.size(); ++i)
    {
        pDrawList->AddLine(vPoints[i - 1], vPoints[i], CURVE_COLOR, 2.0f);
    }
    for (size_t i = 0; i < result.m_vCurveKeys.size(); ++i)
    {
        const bool highlighted = static_cast<int>(i) == dragged || static_cast<int>(i) == hovered;
        pDrawList->AddCircleFilled(toScreen(result.m_vCurveKeys[i]), HANDLE_RADIUS - 1.0f,
                                   highlighted ? SELECTED_COLOR : HANDLE_COLOR);
    }
    DrawCurvePresets(result);
    pStorage->SetInt(draggedId, dragged);
    ImGui::PopID();
    return result;
}
