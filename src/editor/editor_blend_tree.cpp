#include "editor/editor_blend_tree.h"

#include "component.h"
#include "editor/editor.h"
#include "editor/editor_animation_assets.h"
#include "engine/animator.h"
#include "engine/blend_tree.h"
#include "language_manager.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#define lang CLanguageManager::Get()

namespace
{
    constexpr float NODE_WIDTH = 190.0f;
    constexpr float NODE_HEIGHT = 40.0f;
    constexpr float NODE_STEP = 54.0f;
    constexpr float CHILD_COLUMN = 320.0f;
    constexpr float GRAPH_PADDING = 24.0f;
    constexpr float DIAGRAM_HEIGHT = 170.0f;
    constexpr float POINT_RADIUS = 5.0f;
    constexpr ImU32 COLOR_BACKGROUND = IM_COL32(40, 40, 40, 255);
    constexpr ImU32 COLOR_NODE = IM_COL32(92, 92, 92, 255);
    constexpr ImU32 COLOR_TREE = IM_COL32(70, 105, 150, 255);
    constexpr ImU32 COLOR_BORDER = IM_COL32(24, 24, 24, 255);
    constexpr ImU32 COLOR_SELECTED = IM_COL32(90, 165, 255, 255);
    constexpr ImU32 COLOR_WEIGHT = IM_COL32(70, 160, 255, 255);
    constexpr ImU32 COLOR_LINE = IM_COL32(120, 120, 120, 255);
    constexpr ImU32 COLOR_TEXT = IM_COL32(240, 240, 240, 255);
    constexpr ImU32 COLOR_VALUE = IM_COL32(235, 80, 70, 255);

    struct SRange
    {
        float m_Min = 0.0f;
        float m_Max = 1.0f;

        float Normalize(float value) const
        {
            return (value - m_Min) / (m_Max - m_Min);
        }
        float Lerp(float factor) const
        {
            return m_Min + (m_Max - m_Min) * std::clamp(factor, 0.0f, 1.0f);
        }
    };

    template <typename TGetter> SRange FindRange(const std::vector<quark::SBlendTreeChild>& vChildren, TGetter fnValue)
    {
        if (vChildren.empty())
        {
            return {};
        }
        SRange range{ FLT_MAX, -FLT_MAX };
        for (const quark::SBlendTreeChild& child : vChildren)
        {
            range.m_Min = std::min(range.m_Min, fnValue(child));
            range.m_Max = std::max(range.m_Max, fnValue(child));
        }
        if (range.m_Max - range.m_Min < 0.001f)
        {
            range.m_Min -= 1.0f;
            range.m_Max += 1.0f;
        }
        return range;
    }

    SRange GetParameterRange(const quark::SBlendTree& tree, const std::string& name)
    {
        if (tree.m_Type == quark::EBlendTreeType::DIRECT)
        {
            return {};
        }
        const bool isPlane = quark::blend_tree::Is2D(tree.m_Type);
        const bool isVertical = isPlane && name != tree.m_ParameterX;
        return FindRange(tree.m_vChildren,
                         [isPlane, isVertical](const quark::SBlendTreeChild& child)
                         {
                             return isVertical ? child.m_PositionY : isPlane ? child.m_PositionX : child.m_Threshold;
                         });
    }

    const quark::SAnimatorRuntime& GetRuntime(const CAnimatorComponent* pLive)
    {
        static const quark::SAnimatorRuntime s_Empty;
        return pLive ? pLive->m_Runtime : s_Empty;
    }

    float GetValue(const quark::SAnimatorController& controller, const CAnimatorComponent* pLive,
                   const std::string& name)
    {
        return quark::animator::GetParameter(controller, GetRuntime(pLive),
                                             quark::animator::FindParameter(controller, name));
    }

    void SetValue(quark::SAnimatorController& controller, CAnimatorComponent* pLive, const std::string& name,
                  float value)
    {
        const int index = quark::animator::FindParameter(controller, name);
        if (index < 0)
        {
            return;
        }
        if (pLive)
        {
            quark::animator::SetParameter(controller, pLive->m_Runtime, index, value);
        }
        else
        {
            controller.m_vParameters[static_cast<size_t>(index)].m_Default = value;
        }
    }

    std::vector<std::string> GetUsedParameters(const quark::SBlendTree& tree)
    {
        std::vector<std::string> vNames;
        const auto fnAdd = [&vNames](const std::string& name)
        {
            if (!name.empty() && std::find(vNames.begin(), vNames.end(), name) == vNames.end())
            {
                vNames.push_back(name);
            }
        };
        if (tree.m_Type == quark::EBlendTreeType::DIRECT)
        {
            for (const quark::SBlendTreeChild& child : tree.m_vChildren)
            {
                fnAdd(child.m_DirectParameter);
            }
            return vNames;
        }
        fnAdd(tree.m_ParameterX);
        if (quark::blend_tree::Is2D(tree.m_Type))
        {
            fnAdd(tree.m_ParameterY);
        }
        return vNames;
    }

    std::string GetChildName(const quark::SAnimatorController& controller, const quark::SBlendTreeChild& child)
    {
        return child.m_Motion.empty() ? std::string(lang.Word("animator_none_motion"))
                                      : animation_editor::GetMotionName(controller, child.m_Motion);
    }

    void DrawNode(ImDrawList* pDraw, const ImVec2& min, const std::string& label, bool isTree, bool isSelected,
                  float weight)
    {
        constexpr float ROUNDING = 4.0f;
        constexpr float BAR_HEIGHT = 5.0f;
        const ImVec2 max(min.x + NODE_WIDTH, min.y + NODE_HEIGHT);
        pDraw->AddRectFilled(min, max, isTree ? COLOR_TREE : COLOR_NODE, ROUNDING);
        pDraw->AddRectFilled(ImVec2(min.x, max.y - BAR_HEIGHT), max, IM_COL32(30, 30, 30, 255));
        pDraw->AddRectFilled(ImVec2(min.x, max.y - BAR_HEIGHT), ImVec2(min.x + NODE_WIDTH * weight, max.y),
                             COLOR_WEIGHT);
        pDraw->AddRect(min, max, isSelected ? COLOR_SELECTED : COLOR_BORDER, ROUNDING, isSelected ? 2.5f : 1.0f);
        const ImVec2 textSize = ImGui::CalcTextSize(label.c_str());
        const ImVec4 clip(min.x + 4.0f, min.y, max.x - 4.0f, max.y);
        const ImVec2 position(min.x + std::max(6.0f, (NODE_WIDTH - textSize.x) * 0.5f),
                              min.y + (NODE_HEIGHT - BAR_HEIGHT - textSize.y) * 0.5f);
        pDraw->AddText(ImGui::GetFont(), ImGui::GetFontSize(), position, COLOR_TEXT, label.c_str(), nullptr, 0.0f,
                       &clip);
    }

    ImVec2 BeginDiagram(const char* pId, ImVec2& outSize)
    {
        outSize = ImVec2(std::max(ImGui::GetContentRegionAvail().x, 60.0f), DIAGRAM_HEIGHT);
        const ImVec2 min = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton(pId, outSize);
        ImDrawList* pDraw = ImGui::GetWindowDrawList();
        const ImVec2 max(min.x + outSize.x, min.y + outSize.y);
        pDraw->AddRectFilled(min, max, COLOR_BACKGROUND);
        pDraw->AddRect(min, max, COLOR_BORDER);
        return min;
    }
} // anonymous

std::string CBlendTreeEditor::DrawGraph(CEditor& editor, const SAnimatorSource& source,
                                        quark::SAnimatorController& controller, const std::string& motion,
                                        CAnimatorComponent* pLive)
{
    const int treeIndex = quark::animator::FindBlendTree(controller, motion);
    std::string opened;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, COLOR_BACKGROUND);
    ImGui::BeginChild("##BlendTreeGraph", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None,
                      ImGuiWindowFlags_HorizontalScrollbar);
    ImGui::PopStyleColor();
    const quark::SBlendTree& tree = controller.m_vBlendTrees[static_cast<size_t>(treeIndex)];
    const std::vector<float> vWeights = quark::animator::GetBlendWeights(controller, GetRuntime(pLive), tree);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float childrenHeight = NODE_STEP * static_cast<float>(tree.m_vChildren.size());
    const ImVec2 root(origin.x + GRAPH_PADDING,
                      origin.y + GRAPH_PADDING + std::max(0.0f, childrenHeight - NODE_STEP) * 0.5f);
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    int hoveredChild = -1;
    for (size_t i = 0; i < tree.m_vChildren.size(); ++i)
    {
        const ImVec2 min(origin.x + GRAPH_PADDING + CHILD_COLUMN,
                         origin.y + GRAPH_PADDING + NODE_STEP * static_cast<float>(i));
        const ImVec2 start(root.x + NODE_WIDTH, root.y + NODE_HEIGHT * 0.5f);
        const ImVec2 end(min.x, min.y + NODE_HEIGHT * 0.5f);
        const float bend = (end.x - start.x) * 0.5f;
        pDraw->AddBezierCubic(start, ImVec2(start.x + bend, start.y), ImVec2(end.x - bend, end.y), end,
                              vWeights[i] > 0.0f ? COLOR_WEIGHT : COLOR_LINE, 1.5f + vWeights[i] * 2.5f);
        const bool isTree = quark::blend_tree::ParseMotion(tree.m_vChildren[i].m_Motion) >= 0;
        DrawNode(pDraw, min, GetChildName(controller, tree.m_vChildren[i]), isTree,
                 m_SelectedChild == static_cast<int>(i), vWeights[i]);
        if (ImGui::IsWindowHovered() &&
            ImGui::IsMouseHoveringRect(min, ImVec2(min.x + NODE_WIDTH, min.y + NODE_HEIGHT)))
        {
            hoveredChild = static_cast<int>(i);
        }
    }
    DrawNode(pDraw, root, tree.m_Name, true, m_SelectedChild < 0, 1.0f);
    ImGui::Dummy(ImVec2(GRAPH_PADDING * 2.0f + CHILD_COLUMN + NODE_WIDTH,
                        GRAPH_PADDING * 2.0f + std::max(childrenHeight, NODE_STEP * 3.0f)));
    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        m_SelectedChild = hoveredChild;
    }
    if (hoveredChild >= 0 && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        const std::string& child = tree.m_vChildren[static_cast<size_t>(hoveredChild)].m_Motion;
        if (quark::animator::FindBlendTree(controller, child) >= 0)
        {
            opened = child;
        }
        else if (!child.empty())
        {
            editor.m_Ui.m_AnimationWindow.Open(editor, source, child);
        }
    }
    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        m_SelectedChild = hoveredChild;
        ImGui::OpenPopup("##BlendTreeMenu");
    }
    ImGui::SetCursorScreenPos(ImVec2(root.x, root.y + NODE_HEIGHT + 8.0f));
    ImGui::PushItemWidth(NODE_WIDTH * 0.55f);
    ImGui::BeginGroup();
    DrawParameters(controller, tree, pLive);
    ImGui::EndGroup();
    ImGui::PopItemWidth();
    if (ImGui::BeginPopup("##BlendTreeMenu"))
    {
        DrawAddMenu(controller, treeIndex);
        if (ImGui::MenuItem(lang.Word("delete"), nullptr, false, m_SelectedChild >= 0))
        {
            DeleteSelected(controller.m_vBlendTrees[static_cast<size_t>(treeIndex)]);
        }
        ImGui::EndPopup();
    }
    ImGui::EndChild();
    if (!opened.empty())
    {
        ClearSelection();
    }
    return opened;
}

void CBlendTreeEditor::DrawParameters(quark::SAnimatorController& controller, const quark::SBlendTree& tree,
                                      CAnimatorComponent* pLive)
{
    for (const std::string& name : GetUsedParameters(tree))
    {
        const SRange range = GetParameterRange(tree, name);
        float value = GetValue(controller, pLive, name);
        ImGui::PushID(name.c_str());
        if (ImGui::SliderFloat("##Value", &value, range.m_Min, range.m_Max, "%.2f"))
        {
            SetValue(controller, pLive, name, value);
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(name.c_str());
        ImGui::PopID();
    }
}

void CBlendTreeEditor::DrawInspector(CEditor& editor, quark::SAnimatorController& controller, const std::string& motion,
                                     CAnimatorComponent* pLive)
{
    const int treeIndex = quark::animator::FindBlendTree(controller, motion);
    if (treeIndex < 0)
    {
        return;
    }
    quark::SBlendTree& tree = controller.m_vBlendTrees[static_cast<size_t>(treeIndex)];
    ImGui::PushID(tree.m_Id);
    ImGui::SetNextItemWidth(-FLT_MIN);
    std::string name = tree.m_Name;
    if (CAnimatorFields::InputString("##TreeName", name) && !name.empty())
    {
        tree.m_Name = name;
    }
    DrawSettings(controller, tree);
    if (quark::blend_tree::Is2D(tree.m_Type))
    {
        DrawPlaneDiagram(controller, tree, pLive);
    }
    else if (tree.m_Type == quark::EBlendTreeType::SIMPLE_1D && tree.m_vChildren.size() > 1)
    {
        DrawLinearDiagram(controller, tree, pLive);
    }
    DrawParameters(controller, tree, pLive);
    DrawChildren(editor, controller, treeIndex);
    ImGui::PopID();
}

void CBlendTreeEditor::DrawSettings(quark::SAnimatorController& controller, quark::SBlendTree& tree)
{
    if (!CAnimatorFields::BeginGrid("##TreeSettings"))
    {
        return;
    }
    CAnimatorFields::GridLabel(lang.Word("blend_type"));
    const std::array<const char*, 5> apTypes = { "1D", lang.Word("blend_type_simple"), lang.Word("blend_type_freeform"),
                                                 lang.Word("blend_type_cartesian"), lang.Word("blend_type_direct") };
    int type = static_cast<int>(tree.m_Type);
    if (ImGui::Combo("##BlendType", &type, apTypes.data(), static_cast<int>(apTypes.size())))
    {
        tree.m_Type = static_cast<quark::EBlendTreeType>(type);
    }
    if (tree.m_Type != quark::EBlendTreeType::DIRECT)
    {
        CAnimatorFields::GridLabel(lang.Word("animator_parameter"));
        CAnimatorFields::ParameterCombo("##ParameterX", controller, tree.m_ParameterX, true);
    }
    if (quark::blend_tree::Is2D(tree.m_Type))
    {
        CAnimatorFields::GridLabel("");
        CAnimatorFields::ParameterCombo("##ParameterY", controller, tree.m_ParameterY, true);
    }
    if (tree.m_Type == quark::EBlendTreeType::SIMPLE_1D)
    {
        CAnimatorFields::GridLabel(lang.Word("blend_automatic_thresholds"));
        if (ImGui::Checkbox("##Automatic", &tree.m_AutomaticThresholds))
        {
            quark::blend_tree::UpdateThresholds(tree);
        }
    }
    ImGui::EndTable();
}

void CBlendTreeEditor::DrawLinearDiagram(const quark::SAnimatorController& controller, quark::SBlendTree& tree,
                                         CAnimatorComponent* pLive)
{
    constexpr float INSET = 10.0f;
    ImVec2 size;
    const ImVec2 min = BeginDiagram("##LinearDiagram", size);
    const SRange range = GetParameterRange(tree, tree.m_ParameterX);
    const float bottom = min.y + size.y - INSET;
    const float top = min.y + INSET;
    const auto fnX = [&](float value)
    {
        return min.x + INSET + std::clamp(range.Normalize(value), 0.0f, 1.0f) * (size.x - INSET * 2.0f);
    };
    std::vector<size_t> vOrder(tree.m_vChildren.size());
    for (size_t i = 0; i < vOrder.size(); ++i)
    {
        vOrder[i] = i;
    }
    std::stable_sort(vOrder.begin(), vOrder.end(),
                     [&tree](size_t left, size_t right)
                     {
                         return tree.m_vChildren[left].m_Threshold < tree.m_vChildren[right].m_Threshold;
                     });
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < vOrder.size(); ++i)
    {
        const float peak = fnX(tree.m_vChildren[vOrder[i]].m_Threshold);
        const float left = i > 0 ? fnX(tree.m_vChildren[vOrder[i - 1]].m_Threshold) : peak;
        const float right = i + 1 < vOrder.size() ? fnX(tree.m_vChildren[vOrder[i + 1]].m_Threshold) : peak;
        const bool isSelected = m_SelectedChild == static_cast<int>(vOrder[i]);
        const ImU32 fill = isSelected ? IM_COL32(90, 165, 255, 130) : IM_COL32(110, 140, 185, 80);
        pDraw->AddTriangleFilled(ImVec2(left, bottom), ImVec2(peak, top), ImVec2(right, bottom), fill);
        pDraw->AddTriangle(ImVec2(left, bottom), ImVec2(peak, top), ImVec2(right, bottom),
                           isSelected ? COLOR_SELECTED : COLOR_LINE);
    }
    const float value = fnX(GetValue(controller, pLive, tree.m_ParameterX));
    pDraw->AddLine(ImVec2(value, top), ImVec2(value, bottom), COLOR_VALUE, 2.0f);
}

void CBlendTreeEditor::DrawPlaneDiagram(quark::SAnimatorController& controller, quark::SBlendTree& tree,
                                        CAnimatorComponent* pLive)
{
    constexpr float INSET = 16.0f;
    ImVec2 size;
    const ImVec2 min = BeginDiagram("##PlaneDiagram", size);
    float extent = 1.0f;
    for (const quark::SBlendTreeChild& child : tree.m_vChildren)
    {
        extent = std::max({ extent, std::fabs(child.m_PositionX), std::fabs(child.m_PositionY) });
    }
    const ImVec2 center(min.x + size.x * 0.5f, min.y + size.y * 0.5f);
    const float scale = (std::min(size.x, size.y) * 0.5f - INSET) / extent;
    const auto fnPoint = [&](float x, float y)
    {
        return ImVec2(center.x + x * scale, center.y - y * scale);
    };
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    pDraw->AddLine(ImVec2(min.x, center.y), ImVec2(min.x + size.x, center.y), COLOR_LINE);
    pDraw->AddLine(ImVec2(center.x, min.y), ImVec2(center.x, min.y + size.y), COLOR_LINE);
    const std::vector<float> vWeights = quark::animator::GetBlendWeights(controller, GetRuntime(pLive), tree);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const auto fnIsNear = [&mouse](const ImVec2& point)
    {
        return std::hypot(mouse.x - point.x, mouse.y - point.y) <= POINT_RADIUS * 2.0f;
    };
    int hovered = -1;
    for (size_t i = 0; i < tree.m_vChildren.size(); ++i)
    {
        const ImVec2 point = fnPoint(tree.m_vChildren[i].m_PositionX, tree.m_vChildren[i].m_PositionY);
        pDraw->AddCircle(point, POINT_RADIUS + 18.0f * vWeights[i], COLOR_WEIGHT, 24);
        pDraw->AddCircleFilled(point, POINT_RADIUS,
                               m_SelectedChild == static_cast<int>(i) ? COLOR_SELECTED : COLOR_TEXT);
        hovered = fnIsNear(point) ? static_cast<int>(i) : hovered;
    }
    const ImVec2 value =
        fnPoint(GetValue(controller, pLive, tree.m_ParameterX), GetValue(controller, pLive, tree.m_ParameterY));
    pDraw->PushClipRect(min, ImVec2(min.x + size.x, min.y + size.y), true);
    pDraw->AddCircleFilled(value, POINT_RADIUS, COLOR_VALUE);
    pDraw->PopClipRect();
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
    {
        m_DraggingValue = hovered < 0 || fnIsNear(value);
        m_DraggedChild = m_DraggingValue ? -1 : hovered;
        m_SelectedChild = m_DraggingValue ? m_SelectedChild : hovered;
    }
    if (!ImGui::IsItemActive())
    {
        m_DraggingValue = false;
        m_DraggedChild = -1;
        return;
    }
    const float x = std::clamp((mouse.x - center.x) / scale, -extent, extent);
    const float y = std::clamp((center.y - mouse.y) / scale, -extent, extent);
    if (m_DraggingValue)
    {
        SetValue(controller, pLive, tree.m_ParameterX, x);
        SetValue(controller, pLive, tree.m_ParameterY, y);
    }
    else if (m_DraggedChild >= 0 && m_DraggedChild < static_cast<int>(tree.m_vChildren.size()) &&
             ImGui::IsMouseDragging(ImGuiMouseButton_Left))
    {
        tree.m_vChildren[static_cast<size_t>(m_DraggedChild)].m_PositionX = x;
        tree.m_vChildren[static_cast<size_t>(m_DraggedChild)].m_PositionY = y;
    }
}

void CBlendTreeEditor::DrawChildren(CEditor& editor, quark::SAnimatorController& controller, int treeIndex)
{
    const size_t treeSlot = static_cast<size_t>(treeIndex);
    const quark::EBlendTreeType type = controller.m_vBlendTrees[treeSlot].m_Type;
    const bool isPlane = quark::blend_tree::Is2D(type);
    int removed = -1;
    ImGui::SeparatorText(lang.Word("animator_motion"));
    if (ImGui::BeginTable("##Children", isPlane ? 5 : 4, ImGuiTableFlags_BordersOuter | ImGuiTableFlags_RowBg))
    {
        ImGui::TableSetupColumn(lang.Word("animator_motion"), ImGuiTableColumnFlags_WidthStretch, 0.46f);
        if (isPlane)
        {
            ImGui::TableSetupColumn("X", ImGuiTableColumnFlags_WidthStretch, 0.18f);
            ImGui::TableSetupColumn("Y", ImGuiTableColumnFlags_WidthStretch, 0.18f);
        }
        else
        {
            ImGui::TableSetupColumn(type == quark::EBlendTreeType::DIRECT ? lang.Word("animator_parameter")
                                                                          : lang.Word("blend_threshold"),
                                    ImGuiTableColumnFlags_WidthStretch, 0.3f);
        }
        ImGui::TableSetupColumn(lang.Word("speed"), ImGuiTableColumnFlags_WidthStretch, 0.2f);
        ImGui::TableSetupColumn("##Remove", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableHeadersRow();
        for (int i = 0; i < static_cast<int>(controller.m_vBlendTrees[treeSlot].m_vChildren.size()); ++i)
        {
            quark::SBlendTreeChild child = controller.m_vBlendTrees[treeSlot].m_vChildren[static_cast<size_t>(i)];
            ImGui::PushID(i);
            ImGui::TableNextRow();
            if (i == m_SelectedChild)
            {
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(ImGuiCol_Header));
            }
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-FLT_MIN);
            m_Fields.DrawMotion(editor, controller, child.m_Motion);
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (isPlane)
            {
                ImGui::DragFloat("##X", &child.m_PositionX, 0.01f, 0.0f, 0.0f, "%.2f");
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::DragFloat("##Y", &child.m_PositionY, 0.01f, 0.0f, 0.0f, "%.2f");
            }
            else if (type == quark::EBlendTreeType::DIRECT)
            {
                CAnimatorFields::ParameterCombo("##Direct", controller, child.m_DirectParameter, true);
            }
            else
            {
                ImGui::BeginDisabled(controller.m_vBlendTrees[treeSlot].m_AutomaticThresholds);
                ImGui::DragFloat("##Threshold", &child.m_Threshold, 0.01f, 0.0f, 0.0f, "%.2f");
                ImGui::EndDisabled();
            }
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::DragFloat("##TimeScale", &child.m_TimeScale, 0.01f, -quark::blend_tree::MAX_TIME_SCALE,
                             quark::blend_tree::MAX_TIME_SCALE, "%.2f");
            ImGui::TableNextColumn();
            removed = ImGui::Button("-", ImVec2(ImGui::GetFrameHeight(), 0.0f)) ? i : removed;
            ImGui::PopID();
            controller.m_vBlendTrees[treeSlot].m_vChildren[static_cast<size_t>(i)] = child;
        }
        ImGui::EndTable();
    }
    if (removed >= 0)
    {
        m_SelectedChild = removed;
        DeleteSelected(controller.m_vBlendTrees[treeSlot]);
    }
    if (ImGui::Button("+", ImVec2(ImGui::GetFrameHeight(), 0.0f)))
    {
        ImGui::OpenPopup("##AddBlendChild");
    }
    if (ImGui::BeginPopup("##AddBlendChild"))
    {
        DrawAddMenu(controller, treeIndex);
        ImGui::EndPopup();
    }
}

void CBlendTreeEditor::DrawAddMenu(quark::SAnimatorController& controller, int treeIndex)
{
    const bool isFull = controller.m_vBlendTrees[static_cast<size_t>(treeIndex)].m_vChildren.size() >=
        static_cast<size_t>(quark::blend_tree::MAX_CHILDREN);
    if (ImGui::MenuItem(lang.Word("blend_add_motion"), nullptr, false, !isFull))
    {
        quark::blend_tree::AddChild(controller.m_vBlendTrees[static_cast<size_t>(treeIndex)], "");
    }
    if (ImGui::MenuItem(lang.Word("animator_new_blend_tree"), nullptr, false, !isFull))
    {
        const std::string motion = quark::animator::AddBlendTree(controller);
        if (!motion.empty())
        {
            quark::blend_tree::AddChild(controller.m_vBlendTrees[static_cast<size_t>(treeIndex)], motion);
        }
    }
}

void CBlendTreeEditor::DeleteSelected(quark::SBlendTree& tree)
{
    if (m_SelectedChild >= 0 && m_SelectedChild < static_cast<int>(tree.m_vChildren.size()))
    {
        tree.m_vChildren.erase(tree.m_vChildren.begin() + m_SelectedChild);
        quark::blend_tree::UpdateThresholds(tree);
    }
    ClearSelection();
}

void CBlendTreeEditor::ClearSelection()
{
    m_SelectedChild = -1;
    m_DraggedChild = -1;
    m_DraggingValue = false;
}
