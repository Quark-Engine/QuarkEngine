#include "editor/editor_animator_window.h"

#include "assets/asset_references.h"
#include "component.h"
#include "editor/editor.h"
#include "editor/editor_animation_undo.h"
#include "editor/editor_animator_fields.h"
#include "engine/animation_assets.h"
#include "engine/blend_tree.h"
#include "engine/skeletal_animation.h"
#include "entity.h"
#include "language_manager.h"
#include "scene.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <filesystem>

#define lang CLanguageManager::Get()

namespace
{
    constexpr float SIDE_PANEL_WIDTH = 240.0f;
    constexpr float MIN_ZOOM = 0.25f;
    constexpr float MAX_ZOOM = 2.0f;
    constexpr float EDGE_HIT_DISTANCE = 6.0f;
    constexpr float GRID_STEP = 20.0f;
    const ImVec2 STATE_SIZE(170.0f, 40.0f);
    const ImVec2 SPECIAL_SIZE(130.0f, 36.0f);
    const ImU32 COLOR_BACKGROUND = IM_COL32(40, 40, 40, 255);
    const ImU32 COLOR_GRID_MINOR = IM_COL32(48, 48, 48, 255);
    const ImU32 COLOR_GRID_MAJOR = IM_COL32(58, 58, 58, 255);
    const ImU32 COLOR_STATE = IM_COL32(92, 92, 92, 255);
    const ImU32 COLOR_DEFAULT_STATE = IM_COL32(205, 112, 40, 255);
    const ImU32 COLOR_ENTRY = IM_COL32(52, 140, 70, 255);
    const ImU32 COLOR_ANY_STATE = IM_COL32(48, 150, 160, 255);
    const ImU32 COLOR_EXIT = IM_COL32(170, 52, 52, 255);
    const ImU32 COLOR_MACHINE = IM_COL32(78, 92, 118, 255);
    const ImU32 COLOR_PARENT = IM_COL32(112, 84, 140, 255);
    const ImU32 COLOR_BORDER = IM_COL32(24, 24, 24, 255);
    const ImU32 COLOR_SELECTED = IM_COL32(90, 165, 255, 255);
    const ImU32 COLOR_TRANSITION = IM_COL32(210, 210, 210, 255);
    const ImU32 COLOR_MUTED = IM_COL32(220, 70, 70, 255);
    const ImU32 COLOR_SOLO = IM_COL32(90, 200, 90, 255);
    const ImU32 COLOR_PROGRESS = IM_COL32(70, 160, 255, 255);
    const char* const A_PARAMETER_TYPE_KEYS[] = { "float", "int", "bool", "trigger" };
    const char* const A_PARAMETER_BASE_NAMES[] = { "New Float", "New Int", "New Bool", "New Trigger" };
    const char* const A_CONDITION_MODE_KEYS[] = { "greater", "less", "equals", "not_equal" };
    const char* const A_INTERRUPTION_KEYS[] = { "none", "animator_current_state", "animator_next_state",
                                                "animator_current_then_next", "animator_next_then_current" };

    ImVec2 Add(const ImVec2& left, const ImVec2& right)
    {
        return ImVec2(left.x + right.x, left.y + right.y);
    }

    ImVec2 Sub(const ImVec2& left, const ImVec2& right)
    {
        return ImVec2(left.x - right.x, left.y - right.y);
    }

    ImVec2 Scale(const ImVec2& value, float factor)
    {
        return ImVec2(value.x * factor, value.y * factor);
    }

    float Length(const ImVec2& value)
    {
        return std::sqrt(value.x * value.x + value.y * value.y);
    }

    float SegmentDistance(const ImVec2& point, const ImVec2& start, const ImVec2& end)
    {
        const ImVec2 segment = Sub(end, start);
        const float lengthSquared = segment.x * segment.x + segment.y * segment.y;
        const float t = lengthSquared > 0.0f
            ? std::clamp(((point.x - start.x) * segment.x + (point.y - start.y) * segment.y) / lengthSquared, 0.0f,
                         1.0f)
            : 0.0f;
        return Length(Sub(point, Add(start, Scale(segment, t))));
    }

    void DrawArrow(ImDrawList* pDraw, const ImVec2& tip, const ImVec2& direction, float size, ImU32 color)
    {
        const ImVec2 normal(-direction.y, direction.x);
        const ImVec2 back = Sub(tip, Scale(direction, size));
        pDraw->AddTriangleFilled(tip, Add(back, Scale(normal, size * 0.6f)), Sub(back, Scale(normal, size * 0.6f)),
                                 color);
    }

    std::array<ImVec2, 6> GetHexagon(const ImVec2& min, const ImVec2& max)
    {
        const float middle = (min.y + max.y) * 0.5f;
        const float inset = (max.y - min.y) * 0.4f;
        return { ImVec2(min.x, middle), ImVec2(min.x + inset, min.y), ImVec2(max.x - inset, min.y),
                 ImVec2(max.x, middle), ImVec2(max.x - inset, max.y), ImVec2(min.x + inset, max.y) };
    }

    void DrawNodeShape(ImDrawList* pDraw, const ImVec2& min, const ImVec2& max, ImU32 color, bool isMachine,
                       float rounding)
    {
        if (!isMachine)
        {
            pDraw->AddRectFilled(min, max, color, rounding);
            return;
        }
        const std::array<ImVec2, 6> aPoints = GetHexagon(min, max);
        pDraw->AddConvexPolyFilled(aPoints.data(), static_cast<int>(aPoints.size()), color);
    }

    void DrawNodeBorder(ImDrawList* pDraw, const ImVec2& min, const ImVec2& max, ImU32 color, bool isMachine,
                        float rounding, float thickness)
    {
        if (!isMachine)
        {
            pDraw->AddRect(min, max, color, rounding, thickness);
            return;
        }
        const std::array<ImVec2, 6> aPoints = GetHexagon(min, max);
        for (size_t i = 0; i < aPoints.size(); ++i)
        {
            pDraw->AddLine(aPoints[i], aPoints[(i + 1) % aPoints.size()], color, thickness);
        }
    }

    bool ContainsInsensitive(const std::string& text, const char* pFilter)
    {
        const std::string filter = pFilter;
        if (filter.empty())
        {
            return true;
        }
        return std::search(text.begin(), text.end(), filter.begin(), filter.end(),
                           [](char left, char right)
                           {
                               return std::tolower(static_cast<unsigned char>(left)) ==
                                   std::tolower(static_cast<unsigned char>(right));
                           }) != text.end();
    }

    const quark::SSkeletonRig* FindSkeleton(const quark::SAnimatorController& controller)
    {
        for (const quark::SAnimatorLayer& layer : controller.m_vLayers)
        {
            for (const quark::SAnimatorState& state : layer.m_vStates)
            {
                for (const quark::SAnimationClip* pClip :
                     quark::animator::CollectMotionClips(controller, state.m_Motion, CAnimatorComponent::GetResolver()))
                {
                    if (quark::CSkeletonClips::Get().Find(pClip->m_ModelPath, pClip->m_ModelAnimation))
                    {
                        return &quark::CSkeletonClips::Get().GetModel(pClip->m_ModelPath).m_Rig;
                    }
                }
            }
        }
        return nullptr;
    }

    void DrawMaskBone(const quark::SSkeletonRig& skeleton, int bone, bool inherited, std::vector<std::string>& vMask)
    {
        const std::string& name = skeleton.m_vBones[static_cast<size_t>(bone)];
        const auto it = std::find(vMask.begin(), vMask.end(), name);
        bool included = inherited || it != vMask.end();
        ImGui::BeginDisabled(inherited);
        if (ImGui::Checkbox(name.c_str(), &included))
        {
            if (included)
            {
                vMask.push_back(name);
            }
            else
            {
                vMask.erase(it);
            }
        }
        ImGui::EndDisabled();
        ImGui::Indent();
        for (int child = bone + 1; child < static_cast<int>(skeleton.m_vParents.size()); ++child)
        {
            if (skeleton.m_vParents[static_cast<size_t>(child)] == bone)
            {
                DrawMaskBone(skeleton, child, included, vMask);
            }
        }
        ImGui::Unindent();
    }

    void DrawMaskPicker(const quark::SAnimatorController& controller, quark::SAnimatorLayer& layer)
    {
        std::string label = layer.m_vMaskBones.empty() ? lang.Word("none") : layer.m_vMaskBones.front();
        if (layer.m_vMaskBones.size() > 1)
        {
            label += " +" + std::to_string(layer.m_vMaskBones.size() - 1);
        }
        const bool open = ImGui::BeginCombo("##Mask", label.c_str(), ImGuiComboFlags_HeightLarge);
        ImGui::SetItemTooltip("%s", lang.Word("animator_mask_hint"));
        if (!open)
        {
            return;
        }
        if (ImGui::Selectable(lang.Word("none"), layer.m_vMaskBones.empty()))
        {
            layer.m_vMaskBones.clear();
        }
        ImGui::Separator();
        if (const quark::SSkeletonRig* pSkeleton = FindSkeleton(controller))
        {
            for (int bone = 0; bone < static_cast<int>(pSkeleton->m_vParents.size()); ++bone)
            {
                if (pSkeleton->m_vParents[static_cast<size_t>(bone)] < 0)
                {
                    DrawMaskBone(*pSkeleton, bone, false, layer.m_vMaskBones);
                }
            }
        }
        else
        {
            ImGui::TextDisabled("%s", lang.Word("animator_mask_no_skeleton"));
        }
        ImGui::EndCombo();
    }

    std::string SelectedClipAsset(const CEditor& editor)
    {
        if (editor.m_SelectedAssetName.empty())
        {
            return "";
        }
        const std::filesystem::path path = editor.GetSelectedAssetPath();
        return quark::CAnimationAssets::IsClipPath(path.string()) ? animation_editor::ToProjectPath(editor, path) : "";
    }
} // anonymous

void CAnimatorWindow::Open(CEditor& editor, const SAnimatorSource& source)
{
    if (!(source == m_Source))
    {
        m_Source = source;
        m_Layer = 0;
        ShowMachine(quark::animator::ROOT_MACHINE);
        m_Selection = EAnimatorSelection::NONE;
        m_MakingTransition = false;
        m_FramePending = true;
    }
    m_LiveEntityId = source.m_EntityId;
    m_Visible = true;
    m_FocusPending = true;
    editor.RequestSceneRedraw();
}

void CAnimatorWindow::UpdateReferences(const CAssetReferences& references)
{
    references.UpdateReference(m_Source.m_ControllerPath);
}

void CAnimatorWindow::Draw(CEditor& editor)
{
    m_Focused = false;
    if (!m_Visible)
    {
        return;
    }
    FollowSelection(editor);
    ImGui::SetNextWindowSize(ImVec2(900.0f, 520.0f), ImGuiCond_FirstUseEver);
    if (editor.m_Ui.m_Layout.m_BottomDockId != 0)
    {
        ImGui::SetNextWindowDockID(editor.m_Ui.m_Layout.m_BottomDockId, ImGuiCond_FirstUseEver);
    }
    if (m_FocusPending)
    {
        ImGui::SetNextWindowFocus();
        m_FocusPending = false;
    }
    const std::string title = std::string(lang.Word("animator")) + "###AnimatorWindow";
    if (!ImGui::Begin(title.c_str(), &m_Visible))
    {
        ImGui::End();
        return;
    }
    m_Focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    const quark::SAnimatorController* pController = animation_editor::GetController(editor, m_Source);
    if (!pController)
    {
        ImGui::TextDisabled("%s", lang.Word("animator_no_controller"));
        ImGui::End();
        return;
    }
    const quark::SAnimatorController before = *pController;
    quark::SAnimatorController controller = before;
    m_Layer = ClampLayer(controller);
    ImGui::BeginChild("##AnimatorSide", ImVec2(SIDE_PANEL_WIDTH, 0.0f), ImGuiChildFlags_Borders);
    if (ImGui::BeginTabBar("##AnimatorTabs"))
    {
        if (ImGui::BeginTabItem(lang.Word("layers")))
        {
            DrawLayersPanel(editor, controller);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(lang.Word("parameters")))
        {
            DrawParametersPanel(editor, controller);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##AnimatorGraph", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove);
    DrawGraph(editor, controller);
    ImGui::EndChild();
    ImGui::End();
    Commit(editor, before, controller);
}

bool CAnimatorWindow::DrawInspector(CEditor& editor)
{
    m_InspectorFocused = false;
    if (!m_InspectorActive || (m_Selection == EAnimatorSelection::NONE && m_vTreePath.empty()))
    {
        return false;
    }
    if (editor.m_Scene.m_Selected != m_InspectorSceneSelection || editor.m_SelectedAssetName != m_InspectorAssetName)
    {
        m_InspectorActive = false;
        return false;
    }
    const quark::SAnimatorController* pController = animation_editor::GetController(editor, m_Source);
    if (!pController)
    {
        m_InspectorActive = false;
        return false;
    }
    m_InspectorFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    const quark::SAnimatorController before = *pController;
    quark::SAnimatorController controller = before;
    quark::SAnimatorLayer& layer = controller.m_vLayers[static_cast<size_t>(ClampLayer(controller))];
    ImGui::PushID("##AnimatorInspector");
    ValidateView(controller, layer);
    if (!m_vTreePath.empty())
    {
        m_BlendTree.DrawInspector(editor, controller, m_vTreePath.back(), GetLiveAnimator(editor));
        ImGui::PopID();
        Commit(editor, before, controller);
        return true;
    }
    switch (m_Selection)
    {
        case EAnimatorSelection::MACHINE:
            DrawMachineInspector(layer);
            break;
        case EAnimatorSelection::STATE:
            DrawStateInspector(editor, controller, layer);
            break;
        case EAnimatorSelection::TRANSITION:
            DrawTransitionInspector(controller, layer);
            break;
        case EAnimatorSelection::ENTRY:
            ImGui::SeparatorText(lang.Word("animator_entry"));
            DrawTransitionList(layer, quark::animator::ENTRY);
            break;
        case EAnimatorSelection::ANY_STATE:
            ImGui::SeparatorText(lang.Word("any_state"));
            DrawTransitionList(layer, quark::animator::ANY_STATE);
            break;
        case EAnimatorSelection::EXIT:
            ImGui::SeparatorText(lang.Word("animator_exit"));
            break;
        case EAnimatorSelection::PARENT:
        case EAnimatorSelection::NONE:
            break;
    }
    ImGui::PopID();
    Commit(editor, before, controller);
    return true;
}

void CAnimatorWindow::FollowSelection(CEditor& editor)
{
    const CEntity* pEntity = editor.m_Scene.GetSelected();
    if (!pEntity || !pEntity->Get<CAnimatorComponent>())
    {
        return;
    }
    const SAnimatorSource source = animation_editor::SourceForEntity(editor, pEntity->m_Id);
    if (!animation_editor::GetController(editor, source))
    {
        return;
    }
    if (!(source == m_Source))
    {
        m_Source = source;
        m_Layer = 0;
        ShowMachine(quark::animator::ROOT_MACHINE);
        m_Selection = EAnimatorSelection::NONE;
        m_MakingTransition = false;
        m_FramePending = true;
    }
    m_LiveEntityId = pEntity->m_Id;
}

CAnimatorComponent* CAnimatorWindow::GetLiveAnimator(CEditor& editor) const
{
    if (!editor.m_IsPlaying)
    {
        return nullptr;
    }
    CAnimatorComponent* pAnimator = animation_editor::FindAnimator(editor, m_LiveEntityId);
    return pAnimator && animation_editor::SourceForEntity(editor, m_LiveEntityId) == m_Source ? pAnimator : nullptr;
}

void CAnimatorWindow::DrawLayersPanel(CEditor& editor, quark::SAnimatorController& controller)
{
    ImGui::BeginDisabled(controller.m_vLayers.size() >= static_cast<size_t>(quark::animator::MAX_LAYERS));
    if (ImGui::Button("+", ImVec2(ImGui::GetFrameHeight(), 0.0f)))
    {
        quark::SAnimatorLayer layer;
        std::string name = "New Layer";
        for (int suffix = 1; quark::animator::FindLayer(controller, name) >= 0; ++suffix)
        {
            name = "New Layer " + std::to_string(suffix);
        }
        layer.m_Name = name;
        controller.m_vLayers.push_back(std::move(layer));
        m_Layer = static_cast<int>(controller.m_vLayers.size()) - 1;
        Select(editor, EAnimatorSelection::NONE, -1);
        m_FramePending = true;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", lang.Word("animator_add_layer"));
    int removed = -1;
    for (int i = 0; i < static_cast<int>(controller.m_vLayers.size()); ++i)
    {
        quark::SAnimatorLayer& layer = controller.m_vLayers[static_cast<size_t>(i)];
        ImGui::PushID(i);
        const bool selected = i == m_Layer;
        if (ImGui::Selectable(layer.m_Name.c_str(), selected))
        {
            m_Layer = i;
            ShowMachine(quark::animator::ROOT_MACHINE);
            Select(editor, EAnimatorSelection::NONE, -1);
            m_MakingTransition = false;
            m_FramePending = true;
        }
        if (ImGui::BeginPopupContextItem("##LayerMenu"))
        {
            if (ImGui::MenuItem(lang.Word("delete"), nullptr, false, controller.m_vLayers.size() > 1))
            {
                removed = i;
            }
            ImGui::EndPopup();
        }
        if (selected && CAnimatorFields::BeginGrid("##LayerSettings"))
        {
            CAnimatorFields::GridLabel(lang.Word("name"));
            std::string name = layer.m_Name;
            if (CAnimatorFields::InputString("##LayerName", name) && !name.empty() &&
                quark::animator::FindLayer(controller, name) < 0)
            {
                layer.m_Name = name;
            }
            ImGui::BeginDisabled(i == 0);
            CAnimatorFields::GridLabel(lang.Word("animator_weight"));
            ImGui::SliderFloat("##Weight", &layer.m_Weight, 0.0f, 1.0f, "%.2f");
            CAnimatorFields::GridLabel(lang.Word("blending"));
            const char* const apBlending[] = { lang.Word("animator_override"), lang.Word("additive") };
            int blending = static_cast<int>(layer.m_Blending);
            if (ImGui::Combo("##Blending", &blending, apBlending, IM_ARRAYSIZE(apBlending)))
            {
                layer.m_Blending = static_cast<quark::EAnimatorLayerBlending>(blending);
            }
            CAnimatorFields::GridLabel(lang.Word("animator_mask"));
            DrawMaskPicker(controller, layer);
            ImGui::EndDisabled();
            CAnimatorFields::GridLabel(lang.Word("animator_ik_pass"));
            ImGui::Checkbox("##IkPass", &layer.m_IkPass);
            ImGui::SetItemTooltip("%s", lang.Word("animator_ik_pass_hint"));
            ImGui::EndTable();
        }
        ImGui::PopID();
    }
    if (removed >= 0)
    {
        controller.m_vLayers.erase(controller.m_vLayers.begin() + removed);
        ShowMachine(quark::animator::ROOT_MACHINE);
        m_Layer = std::clamp(m_Layer, 0, static_cast<int>(controller.m_vLayers.size()) - 1);
        Select(editor, EAnimatorSelection::NONE, -1);
        m_FramePending = true;
    }
}

void CAnimatorWindow::DrawParametersPanel(CEditor& editor, quark::SAnimatorController& controller)
{
    const float addWidth = ImGui::GetFrameHeight();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - addWidth - ImGui::GetStyle().ItemSpacing.x);
    ImGui::InputTextWithHint("##ParameterFilter", lang.Word("animator_search"), m_aParameterFilter,
                             IM_ARRAYSIZE(m_aParameterFilter));
    ImGui::SameLine();
    ImGui::BeginDisabled(controller.m_vParameters.size() >= static_cast<size_t>(quark::animator::MAX_PARAMETERS));
    if (ImGui::Button("+", ImVec2(addWidth, 0.0f)))
    {
        ImGui::OpenPopup("##AddParameter");
    }
    ImGui::EndDisabled();
    if (ImGui::BeginPopup("##AddParameter"))
    {
        for (int type = 0; type < IM_ARRAYSIZE(A_PARAMETER_TYPE_KEYS); ++type)
        {
            if (ImGui::MenuItem(lang.Word(A_PARAMETER_TYPE_KEYS[type])))
            {
                quark::SAnimatorParameter parameter;
                parameter.m_Type = static_cast<quark::EAnimatorParameterType>(type);
                parameter.m_Name = quark::animator::UniqueParameterName(controller, A_PARAMETER_BASE_NAMES[type]);
                controller.m_vParameters.push_back(std::move(parameter));
            }
        }
        ImGui::EndPopup();
    }
    ImGui::Separator();
    CAnimatorComponent* pLive = GetLiveAnimator(editor);
    const quark::SAnimatorController* pLiveController = pLive ? pLive->GetController() : nullptr;
    if (controller.m_vParameters.empty())
    {
        ImGui::TextDisabled("%s", lang.Word("animator_parameter_list_empty"));
    }
    int removed = -1;
    for (int i = 0; i < static_cast<int>(controller.m_vParameters.size()); ++i)
    {
        quark::SAnimatorParameter& parameter = controller.m_vParameters[static_cast<size_t>(i)];
        if (!ContainsInsensitive(parameter.m_Name, m_aParameterFilter))
        {
            continue;
        }
        ImGui::PushID(i);
        const float valueWidth = 70.0f;
        ImGui::SetNextItemWidth(
            std::max(60.0f, ImGui::GetContentRegionAvail().x - valueWidth - ImGui::GetStyle().ItemSpacing.x));
        std::string name = parameter.m_Name;
        if (CAnimatorFields::InputString("##ParameterName", name) && !name.empty() &&
            quark::animator::FindParameter(controller, name) < 0)
        {
            quark::animator::RenameParameter(controller, i, name);
        }
        if (ImGui::BeginPopupContextItem("##ParameterMenu"))
        {
            if (ImGui::MenuItem(lang.Word("delete")))
            {
                removed = i;
            }
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool live = pLiveController && pLiveController == animation_editor::GetController(editor, m_Source);
        float value = live ? quark::animator::GetParameter(*pLiveController, pLive->m_Runtime, i) : parameter.m_Default;
        bool changed = false;
        switch (parameter.m_Type)
        {
            case quark::EAnimatorParameterType::FLOAT:
                changed = ImGui::DragFloat("##Value", &value, 0.01f, 0.0f, 0.0f, "%.3f");
                break;
            case quark::EAnimatorParameterType::INT:
            {
                int integer = static_cast<int>(std::lround(value));
                changed = ImGui::DragInt("##Value", &integer);
                value = static_cast<float>(integer);
                break;
            }
            case quark::EAnimatorParameterType::BOOL:
            case quark::EAnimatorParameterType::TRIGGER:
            {
                bool enabled = value != 0.0f;
                changed = parameter.m_Type == quark::EAnimatorParameterType::BOOL
                    ? ImGui::Checkbox("##Value", &enabled)
                    : ImGui::RadioButton("##Value", enabled);
                if (parameter.m_Type == quark::EAnimatorParameterType::TRIGGER && changed)
                {
                    enabled = !enabled;
                }
                value = enabled ? 1.0f : 0.0f;
                break;
            }
        }
        if (changed)
        {
            if (live)
            {
                quark::animator::SetParameter(*pLiveController, pLive->m_Runtime, i, value);
            }
            else
            {
                parameter.m_Default = value;
            }
        }
        ImGui::PopID();
    }
    if (removed >= 0)
    {
        quark::animator::RemoveParameter(controller, removed);
    }
}

void CAnimatorWindow::DrawGraph(CEditor& editor, quark::SAnimatorController& controller)
{
    quark::SAnimatorLayer& layer = controller.m_vLayers[static_cast<size_t>(m_Layer)];
    const float headerRight = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    ValidateView(controller, layer);
    DrawBreadcrumb(controller, layer);
    const std::string sourceLabel = m_Source.m_ControllerPath.empty()
        ? animation_editor::GetSourceName(editor, m_Source) + " (" + lang.Word("animator_embedded") + ")"
        : m_Source.m_ControllerPath;
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), headerRight - ImGui::CalcTextSize(sourceLabel.c_str()).x));
    ImGui::TextDisabled("%s", sourceLabel.c_str());
    if (!m_vTreePath.empty())
    {
        DrawBlendTree(editor, controller);
        return;
    }
    const ImVec2 canvasPos = ImGui::GetCursorScreenPos();
    const ImVec2 canvasSize(std::max(ImGui::GetContentRegionAvail().x, 50.0f),
                            std::max(ImGui::GetContentRegionAvail().y, 50.0f));
    ImGui::InvisibleButton("##Canvas", canvasSize,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    const ImGuiIO& io = ImGui::GetIO();
    if (m_FramePending)
    {
        FrameAll(layer, canvasSize);
        m_FramePending = false;
    }
    if (hovered && io.MouseWheel != 0.0f)
    {
        const ImVec2 graph = Scale(Sub(Sub(io.MousePos, canvasPos), m_Pan), 1.0f / m_Zoom);
        m_Zoom = std::clamp(m_Zoom * (1.0f + io.MouseWheel * 0.1f), MIN_ZOOM, MAX_ZOOM);
        m_Pan = Sub(Sub(io.MousePos, canvasPos), Scale(graph, m_Zoom));
    }
    if (active &&
        (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f) ||
         (io.KeyAlt && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))))
    {
        m_Pan = Add(m_Pan, io.MouseDelta);
    }
    m_CanvasOrigin = Add(canvasPos, m_Pan);

    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    const ImVec2 canvasMax = Add(canvasPos, canvasSize);
    pDraw->PushClipRect(canvasPos, canvasMax, true);
    pDraw->AddRectFilled(canvasPos, canvasMax, COLOR_BACKGROUND);
    const float step = GRID_STEP * m_Zoom;
    if (step >= 4.0f)
    {
        const float startX = std::fmod(m_Pan.x, step) - step;
        const float startY = std::fmod(m_Pan.y, step) - step;
        const int firstX = static_cast<int>(std::floor((-m_Pan.x + startX) / step));
        const int firstY = static_cast<int>(std::floor((-m_Pan.y + startY) / step));
        int index = firstX;
        for (float x = startX; x < canvasSize.x; x += step, ++index)
        {
            pDraw->AddLine(ImVec2(canvasPos.x + x, canvasPos.y), ImVec2(canvasPos.x + x, canvasMax.y),
                           index % 5 == 0 ? COLOR_GRID_MAJOR : COLOR_GRID_MINOR);
        }
        index = firstY;
        for (float y = startY; y < canvasSize.y; y += step, ++index)
        {
            pDraw->AddLine(ImVec2(canvasPos.x, canvasPos.y + y), ImVec2(canvasMax.x, canvasPos.y + y),
                           index % 5 == 0 ? COLOR_GRID_MAJOR : COLOR_GRID_MINOR);
        }
    }

    const std::vector<SNodeRef> vNodes = GetVisibleNodes(layer);
    const auto nodeSize = [this](const SNodeRef& node)
    {
        return Scale(GetNodeSize(node), m_Zoom);
    };
    const auto nodeCenter = [&](const SNodeRef& node)
    {
        return Add(ToScreen(GetNodePosition(layer, node)), Scale(nodeSize(node), 0.5f));
    };
    int hoveredNode = -1;
    if (hovered)
    {
        for (int i = static_cast<int>(vNodes.size()) - 1; i >= 0 && hoveredNode < 0; --i)
        {
            const ImVec2 min = ToScreen(GetNodePosition(layer, vNodes[static_cast<size_t>(i)]));
            const ImVec2 max = Add(min, nodeSize(vNodes[static_cast<size_t>(i)]));
            if (ImGui::IsMouseHoveringRect(min, max))
            {
                hoveredNode = i;
            }
        }
    }

    int dropNode = -1;
    for (int i = 0; m_DraggingNode && hovered && i < static_cast<int>(vNodes.size()); ++i)
    {
        const SNodeRef& node = vNodes[static_cast<size_t>(i)];
        const ImVec2 min = ToScreen(GetNodePosition(layer, node));
        const bool accepts = node.m_Kind == EAnimatorSelection::MACHINE || node.m_Kind == EAnimatorSelection::PARENT;
        const bool movable =
            m_DragNode.m_Kind == EAnimatorSelection::STATE || m_DragNode.m_Kind == EAnimatorSelection::MACHINE;
        if (accepts && movable && !(node == m_DragNode) && ImGui::IsMouseHoveringRect(min, Add(min, nodeSize(node))))
        {
            dropNode = i;
        }
    }

    CAnimatorComponent* pLive = GetLiveAnimator(editor);
    const quark::SAnimatorLayerRuntime* pRuntime =
        pLive && pLive->m_Runtime.m_Started && m_Layer < static_cast<int>(pLive->m_Runtime.m_vLayers.size())
        ? &pLive->m_Runtime.m_vLayers[static_cast<size_t>(m_Layer)]
        : nullptr;

    struct SEdge
    {
        SNodeRef m_From;
        SNodeRef m_To;
        std::vector<int> m_vTransitions;
    };
    std::vector<SEdge> vEdges;
    for (int i = 0; i < static_cast<int>(layer.m_vTransitions.size()); ++i)
    {
        const quark::SAnimatorTransition& transition = layer.m_vTransitions[static_cast<size_t>(i)];
        SNodeRef from;
        SNodeRef to;
        if (!MapTransition(layer, transition, from, to))
        {
            continue;
        }
        const auto it = std::find_if(vEdges.begin(), vEdges.end(),
                                     [&from, &to](const SEdge& edge)
                                     {
                                         return edge.m_From == from && edge.m_To == to;
                                     });
        if (it != vEdges.end())
        {
            it->m_vTransitions.push_back(i);
        }
        else
        {
            vEdges.push_back({ from, to, { i } });
        }
    }

    const float thickness = std::clamp(2.0f * m_Zoom, 1.0f, 3.0f);
    const float arrowSize = std::max(5.0f, 9.0f * m_Zoom);
    int hoveredEdge = -1;
    const int defaultState = quark::animator::GetDefaultState(layer, m_Machine);
    if (defaultState >= 0)
    {
        const ImVec2 start = nodeCenter({ EAnimatorSelection::ENTRY, -1 });
        const ImVec2 end = nodeCenter(MapNode(layer, defaultState));
        const float length = Length(Sub(end, start));
        if (length > 1.0f)
        {
            const ImVec2 direction = Scale(Sub(end, start), 1.0f / length);
            pDraw->AddLine(start, end, COLOR_DEFAULT_STATE, thickness);
            DrawArrow(pDraw, Add(Scale(Add(start, end), 0.5f), Scale(direction, arrowSize * 0.5f)), direction,
                      arrowSize, COLOR_DEFAULT_STATE);
        }
    }
    for (int e = 0; e < static_cast<int>(vEdges.size()); ++e)
    {
        const SEdge& edge = vEdges[static_cast<size_t>(e)];
        const bool selected = m_Selection == EAnimatorSelection::TRANSITION &&
            std::find(edge.m_vTransitions.begin(), edge.m_vTransitions.end(), m_SelectedTransition) !=
                edge.m_vTransitions.end();
        const bool activeTransition = pRuntime &&
            std::find(edge.m_vTransitions.begin(), edge.m_vTransitions.end(), pRuntime->m_Transition) !=
                edge.m_vTransitions.end();
        bool allMuted = true;
        bool anySolo = false;
        for (const int index : edge.m_vTransitions)
        {
            allMuted = allMuted && layer.m_vTransitions[static_cast<size_t>(index)].m_Mute;
            anySolo = anySolo || layer.m_vTransitions[static_cast<size_t>(index)].m_Solo;
        }
        const ImU32 color = selected || activeTransition ? COLOR_SELECTED
            : allMuted                                   ? COLOR_MUTED
            : anySolo                                    ? COLOR_SOLO
                                                         : COLOR_TRANSITION;
        const SNodeRef fromNode = edge.m_From;
        const SNodeRef toNode = edge.m_To;
        if (edge.m_From == edge.m_To)
        {
            const ImVec2 min = ToScreen(GetNodePosition(layer, fromNode));
            const ImVec2 size = nodeSize(fromNode);
            const float radius = 11.0f * m_Zoom;
            const ImVec2 center(min.x + size.x - radius * 1.5f, min.y - radius * 0.4f);
            pDraw->AddCircle(center, radius, color, 20, thickness);
            DrawArrow(pDraw, ImVec2(center.x + radius, center.y + arrowSize * 0.3f), ImVec2(0.0f, 1.0f), arrowSize,
                      color);
            if (hovered && hoveredNode < 0 && std::fabs(Length(Sub(io.MousePos, center)) - radius) < EDGE_HIT_DISTANCE)
            {
                hoveredEdge = e;
            }
            continue;
        }
        ImVec2 start = nodeCenter(fromNode);
        ImVec2 end = nodeCenter(toNode);
        const float length = Length(Sub(end, start));
        if (length < 1.0f)
        {
            continue;
        }
        const ImVec2 direction = Scale(Sub(end, start), 1.0f / length);
        const bool hasReverse = std::any_of(vEdges.begin(), vEdges.end(),
                                            [&edge](const SEdge& other)
                                            {
                                                return other.m_From == edge.m_To && other.m_To == edge.m_From;
                                            });
        if (hasReverse)
        {
            const ImVec2 offset = Scale(ImVec2(-direction.y, direction.x), 6.0f * m_Zoom);
            start = Add(start, offset);
            end = Add(end, offset);
        }
        pDraw->AddLine(start, end, color, thickness);
        const ImVec2 middle = Scale(Add(start, end), 0.5f);
        const int arrows = edge.m_vTransitions.size() > 1 ? 3 : 1;
        for (int arrow = 0; arrow < arrows; ++arrow)
        {
            const float shift = (static_cast<float>(arrow) - static_cast<float>(arrows - 1) * 0.5f) * arrowSize;
            DrawArrow(pDraw, Add(middle, Scale(direction, shift + arrowSize * 0.5f)), direction, arrowSize, color);
        }
        if (hovered && hoveredNode < 0 && SegmentDistance(io.MousePos, start, end) < EDGE_HIT_DISTANCE)
        {
            hoveredEdge = e;
        }
    }

    if (m_MakingTransition)
    {
        const ImVec2 start = nodeCenter(m_TransitionSource);
        const ImVec2 end = io.MousePos;
        const float length = Length(Sub(end, start));
        pDraw->AddLine(start, end, COLOR_TRANSITION, thickness);
        if (length > 1.0f)
        {
            DrawArrow(pDraw, end, Scale(Sub(end, start), 1.0f / length), arrowSize, COLOR_TRANSITION);
        }
    }

    ImFont* pFont = ImGui::GetFont();
    const float fontSize = ImGui::GetFontSize() * std::clamp(m_Zoom, 0.6f, 1.4f);
    const float rounding = 4.0f * m_Zoom;
    for (int i = 0; i < static_cast<int>(vNodes.size()); ++i)
    {
        const SNodeRef& node = vNodes[static_cast<size_t>(i)];
        const ImVec2 min = ToScreen(GetNodePosition(layer, node));
        const ImVec2 max = Add(min, nodeSize(node));
        if (max.x < canvasPos.x || max.y < canvasPos.y || min.x > canvasMax.x || min.y > canvasMax.y)
        {
            continue;
        }
        ImU32 fill = COLOR_STATE;
        std::string label;
        bool selected = false;
        switch (node.m_Kind)
        {
            case EAnimatorSelection::ENTRY:
                fill = COLOR_ENTRY;
                label = lang.Word("animator_entry");
                selected = m_Selection == EAnimatorSelection::ENTRY;
                break;
            case EAnimatorSelection::ANY_STATE:
                fill = COLOR_ANY_STATE;
                label = lang.Word("any_state");
                selected = m_Selection == EAnimatorSelection::ANY_STATE;
                break;
            case EAnimatorSelection::EXIT:
                fill = COLOR_EXIT;
                label = lang.Word("animator_exit");
                selected = m_Selection == EAnimatorSelection::EXIT;
                break;
            case EAnimatorSelection::PARENT:
                fill = COLOR_PARENT;
                label = std::string(lang.Word("animator_up")) + " " +
                    GetMachineName(layer, quark::animator::GetNodeMachine(layer, m_Machine));
                break;
            default:
                fill = node.m_StateId == defaultState            ? COLOR_DEFAULT_STATE
                    : node.m_Kind == EAnimatorSelection::MACHINE ? COLOR_MACHINE
                                                                 : COLOR_STATE;
                label = GetNodeName(layer, node.m_StateId);
                selected = m_Selection == node.m_Kind && m_SelectedState == node.m_StateId;
                break;
        }
        const bool isMachine = node.m_Kind == EAnimatorSelection::MACHINE || node.m_Kind == EAnimatorSelection::PARENT;
        const auto fnContains = [&](int state)
        {
            return state >= 0 && state < static_cast<int>(layer.m_vStates.size()) &&
                MapNode(layer, layer.m_vStates[static_cast<size_t>(state)].m_Id) == node;
        };
        DrawNodeShape(pDraw, Add(min, ImVec2(3.0f, 3.0f)), Add(max, ImVec2(3.0f, 3.0f)), IM_COL32(0, 0, 0, 70),
                      isMachine, rounding);
        DrawNodeShape(pDraw, min, max, fill, isMachine, rounding);
        if (pRuntime)
        {
            const bool current = fnContains(pRuntime->m_State);
            const bool next = fnContains(pRuntime->m_NextState);
            if (current || next)
            {
                const float length = std::max(current ? pRuntime->m_Length : pRuntime->m_NextLength, 0.0001f);
                const float time = current ? pRuntime->m_Time : pRuntime->m_NextTime;
                const float progress = std::clamp(time / length - std::floor(time / length), 0.0f, 1.0f);
                const float barHeight = std::max(3.0f, 5.0f * m_Zoom);
                const float inset = isMachine ? (max.y - min.y) * 0.5f : 0.0f;
                const ImVec2 barMin(min.x + inset, max.y - barHeight);
                const ImVec2 barMax(max.x - inset, max.y);
                pDraw->AddRectFilled(barMin, barMax, IM_COL32(30, 30, 30, 255));
                pDraw->AddRectFilled(barMin, ImVec2(barMin.x + (barMax.x - barMin.x) * progress, barMax.y),
                                     COLOR_PROGRESS);
            }
        }
        DrawNodeBorder(pDraw, min, max, selected ? COLOR_SELECTED : COLOR_BORDER, isMachine, rounding,
                       selected ? std::max(2.0f, 2.5f * m_Zoom) : 1.0f);
        const ImVec2 textSize = pFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label.c_str());
        const ImVec2 textPos(min.x + std::max(4.0f, (max.x - min.x - textSize.x) * 0.5f),
                             min.y + (max.y - min.y - textSize.y) * 0.5f);
        const ImVec4 clip(min.x + 2.0f, min.y, max.x - 2.0f, max.y);
        pDraw->AddText(pFont, fontSize, textPos, IM_COL32(240, 240, 240, 255), label.c_str(), nullptr, 0.0f, &clip);
    }

    if (dropNode >= 0)
    {
        const SNodeRef& target = vNodes[static_cast<size_t>(dropNode)];
        const ImVec2 min = ToScreen(GetNodePosition(layer, target));
        DrawNodeBorder(pDraw, min, Add(min, nodeSize(target)), ImGui::GetColorU32(ImGuiCol_DragDropTarget), true, 0.0f,
                       std::max(2.0f, 3.0f * m_Zoom));
    }

    std::filesystem::path draggedClip;
    if (CAnimatorFields::IsDraggedClip(editor, draggedClip) && ImGui::IsMouseHoveringRect(canvasPos, canvasMax) &&
        ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
    {
        pDraw->AddRect(canvasPos, canvasMax, ImGui::GetColorU32(ImGuiCol_DragDropTarget), 0.0f, 2.0f);
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        {
            const ImVec2 graph = ToGraph(io.MousePos);
            const int id = quark::animator::AddState(
                layer, draggedClip.stem().string(), animation_editor::ToProjectPath(editor, draggedClip),
                graph.x - STATE_SIZE.x * 0.5f, graph.y - STATE_SIZE.y * 0.5f, m_Machine);
            if (id >= 0)
            {
                Select(editor, EAnimatorSelection::STATE, id);
            }
        }
    }
    pDraw->PopClipRect();

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !io.KeyAlt)
    {
        if (m_MakingTransition)
        {
            if (hoveredNode >= 0)
            {
                const SNodeRef& target = vNodes[static_cast<size_t>(hoveredNode)];
                const bool isMachine =
                    target.m_Kind == EAnimatorSelection::MACHINE || target.m_Kind == EAnimatorSelection::PARENT;
                if (isMachine)
                {
                    m_MenuNode = target;
                    ImGui::OpenPopup("##AnimatorTargetMenu");
                }
                else
                {
                    CreateTransition(layer, target);
                }
            }
            m_MakingTransition = false;
        }
        else if (hoveredNode >= 0)
        {
            const SNodeRef& node = vNodes[static_cast<size_t>(hoveredNode)];
            Select(editor, node.m_Kind, node.m_StateId);
            m_DragNode = node;
            m_DraggingNode = true;
            m_DragOffset = Sub(ToGraph(io.MousePos), GetNodePosition(layer, node));
        }
        else if (hoveredEdge >= 0)
        {
            Select(editor, EAnimatorSelection::TRANSITION,
                   vEdges[static_cast<size_t>(hoveredEdge)].m_vTransitions.front());
        }
        else
        {
            Select(editor, EAnimatorSelection::NONE, -1);
        }
    }
    if (m_DraggingNode)
    {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && active)
        {
            SetNodePosition(layer, m_DragNode, Sub(ToGraph(io.MousePos), m_DragOffset));
        }
        else
        {
            m_DraggingNode = false;
            if (dropNode >= 0)
            {
                const SNodeRef& target = vNodes[static_cast<size_t>(dropNode)];
                MoveNode(layer, m_DragNode,
                         target.m_Kind == EAnimatorSelection::MACHINE
                             ? target.m_StateId
                             : quark::animator::GetNodeMachine(layer, m_Machine));
                Select(editor, EAnimatorSelection::NONE, -1);
            }
        }
    }
    if (hovered && hoveredNode >= 0 && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        OpenNode(editor, controller, vNodes[static_cast<size_t>(hoveredNode)]);
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
    {
        if (m_MakingTransition)
        {
            m_MakingTransition = false;
        }
        else if (hoveredNode >= 0 && vNodes[static_cast<size_t>(hoveredNode)].m_Kind != EAnimatorSelection::EXIT &&
                 vNodes[static_cast<size_t>(hoveredNode)].m_Kind != EAnimatorSelection::PARENT)
        {
            m_MenuNode = vNodes[static_cast<size_t>(hoveredNode)];
            Select(editor, m_MenuNode.m_Kind, m_MenuNode.m_StateId);
            ImGui::OpenPopup("##AnimatorNodeMenu");
        }
        else if (hoveredEdge >= 0)
        {
            Select(editor, EAnimatorSelection::TRANSITION,
                   vEdges[static_cast<size_t>(hoveredEdge)].m_vTransitions.front());
            ImGui::OpenPopup("##AnimatorTransitionMenu");
        }
        else
        {
            m_MenuGraphPosition = ToGraph(io.MousePos);
            ImGui::OpenPopup("##AnimatorCanvasMenu");
        }
    }
    if (m_Focused && !io.WantTextInput)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
        {
            DeleteSelection(controller);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            m_MakingTransition = false;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_A, false) || ImGui::IsKeyPressed(ImGuiKey_F, false))
        {
            FrameAll(layer, canvasSize);
        }
    }
    DrawCanvasMenu(editor, controller);
    DrawNodeMenu(controller);
    DrawTargetMenu(layer);
    if (ImGui::BeginPopup("##AnimatorTransitionMenu"))
    {
        if (ImGui::MenuItem(lang.Word("delete")))
        {
            DeleteSelection(controller);
        }
        ImGui::EndPopup();
    }
}

void CAnimatorWindow::DrawCanvasMenu(CEditor& editor, quark::SAnimatorController& controller)
{
    if (!ImGui::BeginPopup("##AnimatorCanvasMenu"))
    {
        return;
    }
    quark::SAnimatorLayer& layer = controller.m_vLayers[static_cast<size_t>(m_Layer)];
    if (ImGui::BeginMenu(lang.Word("animator_create_state")))
    {
        const ImVec2 position(m_MenuGraphPosition.x - STATE_SIZE.x * 0.5f, m_MenuGraphPosition.y - STATE_SIZE.y * 0.5f);
        if (ImGui::MenuItem(lang.Word("animator_empty_state")))
        {
            const int id = quark::animator::AddState(layer, "New State", "", position.x, position.y, m_Machine);
            if (id >= 0)
            {
                Select(editor, EAnimatorSelection::STATE, id);
            }
        }
        const std::string clip = SelectedClipAsset(editor);
        if (ImGui::MenuItem(lang.Word("animator_from_selected_clip"), nullptr, false, !clip.empty()))
        {
            const int id = quark::animator::AddState(layer, std::filesystem::path(clip).stem().string(), clip,
                                                     position.x, position.y, m_Machine);
            if (id >= 0)
            {
                Select(editor, EAnimatorSelection::STATE, id);
            }
        }
        if (ImGui::MenuItem(lang.Word("animator_from_new_blend_tree")))
        {
            const std::string motion = quark::animator::AddBlendTree(controller);
            const int id = quark::animator::AddState(layer, "Blend Tree", motion, position.x, position.y, m_Machine);
            if (id >= 0)
            {
                Select(editor, EAnimatorSelection::STATE, id);
            }
        }
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem(lang.Word("animator_create_sub_state_machine")))
    {
        const int id =
            quark::animator::AddMachine(layer, "New StateMachine", m_MenuGraphPosition.x - STATE_SIZE.x * 0.5f,
                                        m_MenuGraphPosition.y - STATE_SIZE.y * 0.5f, m_Machine);
        if (id >= 0)
        {
            Select(editor, EAnimatorSelection::MACHINE, id);
        }
    }
    ImGui::EndPopup();
}

void CAnimatorWindow::DrawNodeMenu(quark::SAnimatorController& controller)
{
    if (!ImGui::BeginPopup("##AnimatorNodeMenu"))
    {
        return;
    }
    quark::SAnimatorLayer& layer = controller.m_vLayers[static_cast<size_t>(m_Layer)];
    if (ImGui::MenuItem(lang.Word("animator_make_transition")))
    {
        m_TransitionSource = m_MenuNode;
        m_MakingTransition = true;
    }
    if (m_MenuNode.m_Kind == EAnimatorSelection::STATE || m_MenuNode.m_Kind == EAnimatorSelection::MACHINE)
    {
        if (ImGui::MenuItem(lang.Word("animator_set_default_state"), nullptr, false,
                            quark::animator::GetDefaultState(layer, m_Machine) != m_MenuNode.m_StateId))
        {
            quark::animator::SetDefaultState(layer, m_Machine, m_MenuNode.m_StateId);
        }
        ImGui::Separator();
        if (ImGui::MenuItem(lang.Word("delete")))
        {
            DeleteSelection(controller);
        }
    }
    ImGui::EndPopup();
}

void CAnimatorWindow::DrawStateInspector(CEditor& editor, quark::SAnimatorController& controller,
                                         quark::SAnimatorLayer& layer)
{
    const int index = quark::animator::FindState(layer, m_SelectedState);
    if (index < 0)
    {
        m_Selection = EAnimatorSelection::NONE;
        return;
    }
    quark::SAnimatorState& state = layer.m_vStates[static_cast<size_t>(index)];
    ImGui::SetNextItemWidth(-FLT_MIN);
    std::string name = state.m_Name;
    if (CAnimatorFields::InputString("##StateName", name) && !name.empty() &&
        !quark::animator::IsNodeNameUsed(layer, state.m_Machine, name, state.m_Id))
    {
        state.m_Name = name;
    }
    if (CAnimatorFields::BeginGrid("##StateHeader"))
    {
        CAnimatorFields::GridLabel(lang.Word("tag"));
        CAnimatorFields::InputString("##StateTag", state.m_Tag);
        ImGui::EndTable();
    }
    ImGui::Separator();
    if (CAnimatorFields::BeginGrid("##StateProperties"))
    {
        CAnimatorFields::GridLabel(lang.Word("animator_motion"));
        std::string motion = state.m_Motion;
        if (m_Fields.DrawMotion(editor, controller, motion))
        {
            state.m_Motion = motion;
        }
        CAnimatorFields::GridLabel(lang.Word("speed"));
        ImGui::DragFloat("##Speed", &state.m_Speed, 0.01f, -quark::animator::MAX_SPEED, quark::animator::MAX_SPEED,
                         "%g");
        CAnimatorFields::GridLabel(lang.Word("animator_multiplier"));
        ImGui::Checkbox("##SpeedParameterActive", &state.m_SpeedParameterActive);
        ImGui::SetItemTooltip("%s", lang.Word("animator_parameter"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::BeginDisabled(!state.m_SpeedParameterActive);
        CAnimatorFields::ParameterCombo("##SpeedParameter", controller, state.m_SpeedParameter, true);
        ImGui::EndDisabled();
        CAnimatorFields::GridLabel(lang.Word("animator_cycle_offset"));
        ImGui::BeginDisabled(state.m_CycleOffsetParameterActive);
        ImGui::SetNextItemWidth(std::max(40.0f, ImGui::GetContentRegionAvail().x * 0.45f));
        ImGui::DragFloat("##CycleOffset", &state.m_CycleOffset, 0.01f, 0.0f, 1.0f, "%.2f");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::Checkbox("##CycleParameterActive", &state.m_CycleOffsetParameterActive);
        ImGui::SetItemTooltip("%s", lang.Word("animator_parameter"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::BeginDisabled(!state.m_CycleOffsetParameterActive);
        CAnimatorFields::ParameterCombo("##CycleParameter", controller, state.m_CycleOffsetParameter, true);
        ImGui::EndDisabled();
        CAnimatorFields::GridLabel(lang.Word("animator_write_defaults"));
        ImGui::Checkbox("##WriteDefaults", &state.m_WriteDefaults);
        ImGui::EndTable();
    }
    if (quark::animator::FindBlendTree(controller, state.m_Motion) >= 0 &&
        ImGui::Button(lang.Word("blend_edit"), ImVec2(-FLT_MIN, 0.0f)))
    {
        OpenBlendTree(state.m_Id, state.m_Motion);
    }
    ImGui::SeparatorText(lang.Word("transitions"));
    DrawTransitionList(layer, state.m_Id);
}

void CAnimatorWindow::DrawMachineInspector(quark::SAnimatorLayer& layer)
{
    const int index = quark::animator::FindMachine(layer, m_SelectedState);
    if (index < 0)
    {
        m_Selection = EAnimatorSelection::NONE;
        return;
    }
    quark::SAnimatorStateMachine& machine = layer.m_vMachines[static_cast<size_t>(index)];
    ImGui::SeparatorText(lang.Word("animator_state_machine"));
    ImGui::SetNextItemWidth(-FLT_MIN);
    std::string name = machine.m_Name;
    if (CAnimatorFields::InputString("##MachineName", name) && !name.empty() &&
        !quark::animator::IsNodeNameUsed(layer, machine.m_Parent, name, machine.m_Id))
    {
        machine.m_Name = name;
    }
    ImGui::SeparatorText(lang.Word("transitions"));
    DrawTransitionList(layer, machine.m_Id);
}

void CAnimatorWindow::DrawTransitionInspector(quark::SAnimatorController& controller, quark::SAnimatorLayer& layer)
{
    if (m_SelectedTransition < 0 || m_SelectedTransition >= static_cast<int>(layer.m_vTransitions.size()))
    {
        m_Selection = EAnimatorSelection::NONE;
        return;
    }
    const quark::SAnimatorTransition selected = layer.m_vTransitions[static_cast<size_t>(m_SelectedTransition)];
    ImGui::TextUnformatted(
        (GetNodeName(layer, selected.m_From) + "  ->  " + GetNodeName(layer, selected.m_To)).c_str());
    std::vector<int> vSiblings;
    for (int i = 0; i < static_cast<int>(layer.m_vTransitions.size()); ++i)
    {
        const quark::SAnimatorTransition& transition = layer.m_vTransitions[static_cast<size_t>(i)];
        if (transition.m_From == selected.m_From && transition.m_To == selected.m_To &&
            transition.m_Machine == selected.m_Machine)
        {
            vSiblings.push_back(i);
        }
    }
    if (ImGui::BeginTable("##TransitionSiblings", 3, ImGuiTableFlags_BordersOuter | ImGuiTableFlags_RowBg))
    {
        ImGui::TableSetupColumn(lang.Word("transitions"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(lang.Word("animator_solo"), ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn(lang.Word("mute"), ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableHeadersRow();
        for (const int index : vSiblings)
        {
            DrawTransitionRow(layer, index);
        }
        ImGui::EndTable();
    }
    quark::SAnimatorTransition& transition = layer.m_vTransitions[static_cast<size_t>(m_SelectedTransition)];
    if (transition.m_From != quark::animator::ENTRY && quark::animator::FindMachine(layer, transition.m_From) < 0)
    {
        ImGui::Checkbox(lang.Word("animator_has_exit_time"), &transition.m_HasExitTime);
        if (ImGui::TreeNodeEx(lang.Word("animator_settings"), ImGuiTreeNodeFlags_DefaultOpen))
        {
            DrawTransitionSettings(transition);
            ImGui::TreePop();
        }
        if (!transition.m_HasExitTime && transition.m_vConditions.empty())
        {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%s", lang.Word("animator_transition_invalid"));
            ImGui::PopTextWrapPos();
        }
    }
    ImGui::SeparatorText(lang.Word("animator_conditions"));
    DrawConditions(controller, transition);
}

void CAnimatorWindow::DrawTransitionList(quark::SAnimatorLayer& layer, int from)
{
    std::vector<int> vIndices;
    for (int i = 0; i < static_cast<int>(layer.m_vTransitions.size()); ++i)
    {
        const quark::SAnimatorTransition& transition = layer.m_vTransitions[static_cast<size_t>(i)];
        if (transition.m_From == from && (from != quark::animator::ENTRY || transition.m_Machine == m_Machine))
        {
            vIndices.push_back(i);
        }
    }
    if (vIndices.empty())
    {
        ImGui::TextDisabled("%s", lang.Word("animator_no_transitions"));
        return;
    }
    if (!ImGui::BeginTable("##TransitionList", 4, ImGuiTableFlags_BordersOuter | ImGuiTableFlags_RowBg))
    {
        return;
    }
    ImGui::TableSetupColumn(lang.Word("transitions"), ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn(lang.Word("animator_solo"), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn(lang.Word("mute"), ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("##Order", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableHeadersRow();
    int moveFrom = -1;
    int moveTo = -1;
    for (size_t i = 0; i < vIndices.size(); ++i)
    {
        DrawTransitionRow(layer, vIndices[i]);
        ImGui::TableNextColumn();
        ImGui::PushID(vIndices[i]);
        ImGui::BeginDisabled(i == 0);
        if (ImGui::ArrowButton("##Up", ImGuiDir_Up))
        {
            moveFrom = vIndices[i];
            moveTo = vIndices[i - 1];
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 2.0f);
        ImGui::BeginDisabled(i + 1 == vIndices.size());
        if (ImGui::ArrowButton("##Down", ImGuiDir_Down))
        {
            moveFrom = vIndices[i];
            moveTo = vIndices[i + 1];
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    ImGui::EndTable();
    if (moveFrom >= 0 && moveTo >= 0)
    {
        std::swap(layer.m_vTransitions[static_cast<size_t>(moveFrom)],
                  layer.m_vTransitions[static_cast<size_t>(moveTo)]);
        if (m_SelectedTransition == moveFrom)
        {
            m_SelectedTransition = moveTo;
        }
        else if (m_SelectedTransition == moveTo)
        {
            m_SelectedTransition = moveFrom;
        }
    }
}

void CAnimatorWindow::DrawTransitionRow(quark::SAnimatorLayer& layer, int index)
{
    quark::SAnimatorTransition& transition = layer.m_vTransitions[static_cast<size_t>(index)];
    ImGui::PushID(index);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    const std::string label = GetNodeName(layer, transition.m_From) + " -> " + GetNodeName(layer, transition.m_To);
    if (ImGui::Selectable(label.c_str(), m_Selection == EAnimatorSelection::TRANSITION && m_SelectedTransition == index,
                          ImGuiSelectableFlags_AllowOverlap))
    {
        m_Selection = EAnimatorSelection::TRANSITION;
        m_SelectedTransition = index;
    }
    ImGui::TableNextColumn();
    ImGui::Checkbox("##Solo", &transition.m_Solo);
    ImGui::TableNextColumn();
    ImGui::Checkbox("##Mute", &transition.m_Mute);
    ImGui::PopID();
}

void CAnimatorWindow::DrawTransitionSettings(quark::SAnimatorTransition& transition)
{
    if (!CAnimatorFields::BeginGrid("##TransitionSettings"))
    {
        return;
    }
    CAnimatorFields::GridLabel(lang.Word("exit_time"));
    ImGui::BeginDisabled(!transition.m_HasExitTime);
    ImGui::DragFloat("##ExitTime", &transition.m_ExitTime, 0.01f, 0.0f, 100.0f, "%.2f");
    ImGui::EndDisabled();
    CAnimatorFields::GridLabel(lang.Word("animator_fixed_duration"));
    ImGui::Checkbox("##FixedDuration", &transition.m_FixedDuration);
    CAnimatorFields::GridLabel(transition.m_FixedDuration ? lang.Word("animator_duration_seconds")
                                                          : lang.Word("animator_duration_percent"));
    ImGui::DragFloat("##Duration", &transition.m_Duration, 0.01f, 0.0f, 100.0f, "%.2f");
    CAnimatorFields::GridLabel(lang.Word("animator_transition_offset"));
    ImGui::DragFloat("##Offset", &transition.m_Offset, 0.01f, 0.0f, 1.0f, "%.2f");
    CAnimatorFields::GridLabel(lang.Word("animator_interruption_source"));
    int source = static_cast<int>(transition.m_InterruptionSource);
    std::array<const char*, IM_ARRAYSIZE(A_INTERRUPTION_KEYS)> apSources{};
    for (size_t i = 0; i < apSources.size(); ++i)
    {
        apSources[i] = lang.Word(A_INTERRUPTION_KEYS[i]);
    }
    if (ImGui::Combo("##InterruptionSource", &source, apSources.data(), static_cast<int>(apSources.size())))
    {
        transition.m_InterruptionSource = static_cast<quark::EAnimatorInterruptionSource>(source);
    }
    const bool orderedAvailable =
        transition.m_InterruptionSource == quark::EAnimatorInterruptionSource::CURRENT_STATE ||
        transition.m_InterruptionSource == quark::EAnimatorInterruptionSource::CURRENT_THEN_NEXT ||
        transition.m_InterruptionSource == quark::EAnimatorInterruptionSource::NEXT_THEN_CURRENT;
    CAnimatorFields::GridLabel(lang.Word("animator_ordered_interruption"));
    ImGui::BeginDisabled(!orderedAvailable);
    ImGui::Checkbox("##OrderedInterruption", &transition.m_OrderedInterruption);
    ImGui::EndDisabled();
    if (transition.m_From == quark::animator::ANY_STATE)
    {
        CAnimatorFields::GridLabel(lang.Word("animator_can_transition_to_self"));
        ImGui::Checkbox("##CanTransitionToSelf", &transition.m_CanTransitionToSelf);
    }
    ImGui::EndTable();
}

void CAnimatorWindow::DrawConditions(const quark::SAnimatorController& controller,
                                     quark::SAnimatorTransition& transition)
{
    if (controller.m_vParameters.empty())
    {
        ImGui::TextDisabled("%s", lang.Word("animator_parameter_list_empty"));
        return;
    }
    if (transition.m_vConditions.empty())
    {
        ImGui::TextDisabled("%s", lang.Word("animator_conditions_empty"));
    }
    int removed = -1;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float removeWidth = ImGui::GetFrameHeight();
    for (int i = 0; i < static_cast<int>(transition.m_vConditions.size()); ++i)
    {
        quark::SAnimatorCondition& condition = transition.m_vConditions[static_cast<size_t>(i)];
        ImGui::PushID(i);
        const float width = std::max(30.0f, (ImGui::GetContentRegionAvail().x - removeWidth - spacing * 3.0f) / 3.0f);
        ImGui::SetNextItemWidth(width);
        if (CAnimatorFields::ParameterCombo("##Parameter", controller, condition.m_Parameter, false))
        {
            const int parameter = quark::animator::FindParameter(controller, condition.m_Parameter);
            const quark::EAnimatorParameterType type =
                controller.m_vParameters[static_cast<size_t>(std::max(parameter, 0))].m_Type;
            if (!quark::animator::IsConditionModeAllowed(type, condition.m_Mode))
            {
                condition.m_Mode = quark::animator::DefaultConditionMode(type);
            }
        }
        const int parameter = quark::animator::FindParameter(controller, condition.m_Parameter);
        const quark::EAnimatorParameterType type = parameter >= 0
            ? controller.m_vParameters[static_cast<size_t>(parameter)].m_Type
            : quark::EAnimatorParameterType::TRIGGER;
        ImGui::SameLine();
        if (type == quark::EAnimatorParameterType::BOOL)
        {
            ImGui::SetNextItemWidth(width);
            int mode = condition.m_Mode == quark::EAnimatorConditionMode::IF_NOT ? 1 : 0;
            const char* const apModes[] = { "true", "false" };
            if (ImGui::Combo("##BoolMode", &mode, apModes, IM_ARRAYSIZE(apModes)))
            {
                condition.m_Mode =
                    mode == 1 ? quark::EAnimatorConditionMode::IF_NOT : quark::EAnimatorConditionMode::IF;
            }
            ImGui::SameLine();
            ImGui::Dummy(ImVec2(width, 0.0f));
        }
        else if (type == quark::EAnimatorParameterType::FLOAT || type == quark::EAnimatorParameterType::INT)
        {
            ImGui::SetNextItemWidth(width);
            const int firstMode = static_cast<int>(quark::EAnimatorConditionMode::GREATER);
            int mode = static_cast<int>(condition.m_Mode) - firstMode;
            if (ImGui::BeginCombo("##Mode", lang.Word(A_CONDITION_MODE_KEYS[std::clamp(mode, 0, 3)])))
            {
                for (int candidate = 0; candidate < IM_ARRAYSIZE(A_CONDITION_MODE_KEYS); ++candidate)
                {
                    const auto value = static_cast<quark::EAnimatorConditionMode>(candidate + firstMode);
                    if (quark::animator::IsConditionModeAllowed(type, value) &&
                        ImGui::Selectable(lang.Word(A_CONDITION_MODE_KEYS[candidate]), candidate == mode))
                    {
                        condition.m_Mode = value;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(width);
            if (type == quark::EAnimatorParameterType::INT)
            {
                int threshold = static_cast<int>(std::lround(condition.m_Threshold));
                if (ImGui::DragInt("##Threshold", &threshold))
                {
                    condition.m_Threshold = static_cast<float>(threshold);
                }
            }
            else
            {
                ImGui::DragFloat("##Threshold", &condition.m_Threshold, 0.01f, 0.0f, 0.0f, "%g");
            }
        }
        else
        {
            ImGui::Dummy(ImVec2(width * 2.0f + spacing, 0.0f));
        }
        ImGui::SameLine();
        if (ImGui::Button("-", ImVec2(removeWidth, 0.0f)))
        {
            removed = i;
        }
        ImGui::PopID();
    }
    if (removed >= 0)
    {
        transition.m_vConditions.erase(transition.m_vConditions.begin() + removed);
    }
    ImGui::BeginDisabled(transition.m_vConditions.size() >= static_cast<size_t>(quark::animator::MAX_CONDITIONS));
    if (ImGui::Button("+", ImVec2(removeWidth, 0.0f)))
    {
        const quark::SAnimatorParameter& first = controller.m_vParameters.front();
        quark::SAnimatorCondition condition;
        condition.m_Parameter = first.m_Name;
        condition.m_Mode = quark::animator::DefaultConditionMode(first.m_Type);
        transition.m_vConditions.push_back(std::move(condition));
    }
    ImGui::EndDisabled();
}

std::vector<CAnimatorWindow::SNodeRef> CAnimatorWindow::GetVisibleNodes(const quark::SAnimatorLayer& layer) const
{
    std::vector<SNodeRef> vNodes = { { EAnimatorSelection::ENTRY, -1 },
                                     { EAnimatorSelection::ANY_STATE, -1 },
                                     { EAnimatorSelection::EXIT, -1 } };
    if (m_Machine != quark::animator::ROOT_MACHINE)
    {
        vNodes.push_back({ EAnimatorSelection::PARENT, -1 });
    }
    for (const quark::SAnimatorStateMachine& machine : layer.m_vMachines)
    {
        if (machine.m_Parent == m_Machine)
        {
            vNodes.push_back({ EAnimatorSelection::MACHINE, machine.m_Id });
        }
    }
    for (const quark::SAnimatorState& state : layer.m_vStates)
    {
        if (state.m_Machine == m_Machine)
        {
            vNodes.push_back({ EAnimatorSelection::STATE, state.m_Id });
        }
    }
    return vNodes;
}

CAnimatorWindow::SNodeRef CAnimatorWindow::MapNode(const quark::SAnimatorLayer& layer, int id) const
{
    const bool isMachine = quark::animator::FindMachine(layer, id) >= 0;
    std::vector<int> vChain = quark::animator::GetMachineChain(layer, quark::animator::GetNodeMachine(layer, id));
    if (vChain.back() == m_Machine)
    {
        return { isMachine ? EAnimatorSelection::MACHINE : EAnimatorSelection::STATE, id };
    }
    vChain.push_back(id);
    const auto it = std::find(vChain.begin(), vChain.end(), m_Machine);
    return it == vChain.end() || it + 1 == vChain.end() ? SNodeRef{ EAnimatorSelection::PARENT, -1 }
                                                        : SNodeRef{ EAnimatorSelection::MACHINE, *(it + 1) };
}

bool CAnimatorWindow::MapTransition(const quark::SAnimatorLayer& layer, const quark::SAnimatorTransition& transition,
                                    SNodeRef& outFrom, SNodeRef& outTo) const
{
    const bool fromAny = transition.m_From == quark::animator::ANY_STATE;
    const bool fromEntry = transition.m_From == quark::animator::ENTRY;
    const bool toExit = transition.m_To == quark::animator::EXIT;
    outFrom = fromAny ? SNodeRef{ EAnimatorSelection::ANY_STATE, -1 }
        : fromEntry   ? SNodeRef{ EAnimatorSelection::ENTRY, -1 }
                      : MapNode(layer, transition.m_From);
    outTo = toExit ? SNodeRef{ EAnimatorSelection::EXIT, -1 } : MapNode(layer, transition.m_To);
    if (fromAny)
    {
        return outTo.m_Kind != EAnimatorSelection::PARENT;
    }
    if (fromEntry)
    {
        return transition.m_Machine == m_Machine;
    }
    if (toExit)
    {
        return outFrom.m_StateId == transition.m_From;
    }
    return !(outFrom == outTo) || transition.m_From == transition.m_To;
}

ImVec2 CAnimatorWindow::GetNodeSize(const SNodeRef& node)
{
    const bool isSpecial = node.m_Kind == EAnimatorSelection::ENTRY || node.m_Kind == EAnimatorSelection::ANY_STATE ||
        node.m_Kind == EAnimatorSelection::EXIT;
    return isSpecial ? SPECIAL_SIZE : STATE_SIZE;
}

CAnimatorWindow::SNodePosition CAnimatorWindow::FindNodePosition(quark::SAnimatorLayer& layer,
                                                                 const SNodeRef& node) const
{
    const int current = quark::animator::FindMachine(layer, m_Machine);
    quark::SAnimatorStateMachine* pMachine = current >= 0 ? &layer.m_vMachines[static_cast<size_t>(current)] : nullptr;
    switch (node.m_Kind)
    {
        case EAnimatorSelection::ENTRY:
            return pMachine ? SNodePosition{ &pMachine->m_EntryX, &pMachine->m_EntryY }
                            : SNodePosition{ &layer.m_EntryX, &layer.m_EntryY };
        case EAnimatorSelection::ANY_STATE:
            return pMachine ? SNodePosition{ &pMachine->m_AnyStateX, &pMachine->m_AnyStateY }
                            : SNodePosition{ &layer.m_AnyStateX, &layer.m_AnyStateY };
        case EAnimatorSelection::EXIT:
            return pMachine ? SNodePosition{ &pMachine->m_ExitX, &pMachine->m_ExitY }
                            : SNodePosition{ &layer.m_ExitX, &layer.m_ExitY };
        case EAnimatorSelection::PARENT:
            return pMachine ? SNodePosition{ &pMachine->m_ParentX, &pMachine->m_ParentY } : SNodePosition{};
        default:
            break;
    }
    if (const int state = quark::animator::FindState(layer, node.m_StateId); state >= 0)
    {
        quark::SAnimatorState& target = layer.m_vStates[static_cast<size_t>(state)];
        return { &target.m_X, &target.m_Y };
    }
    if (const int machine = quark::animator::FindMachine(layer, node.m_StateId); machine >= 0)
    {
        quark::SAnimatorStateMachine& target = layer.m_vMachines[static_cast<size_t>(machine)];
        return { &target.m_X, &target.m_Y };
    }
    return {};
}

ImVec2 CAnimatorWindow::GetNodePosition(quark::SAnimatorLayer& layer, const SNodeRef& node) const
{
    const SNodePosition position = FindNodePosition(layer, node);
    return position.m_pX ? ImVec2(*position.m_pX, *position.m_pY) : ImVec2(0.0f, 0.0f);
}

void CAnimatorWindow::SetNodePosition(quark::SAnimatorLayer& layer, const SNodeRef& node, const ImVec2& position) const
{
    const SNodePosition target = FindNodePosition(layer, node);
    if (target.m_pX)
    {
        *target.m_pX = std::round(position.x);
        *target.m_pY = std::round(position.y);
    }
}

void CAnimatorWindow::MoveNode(quark::SAnimatorLayer& layer, const SNodeRef& node, int machine) const
{
    if (!quark::animator::MoveToMachine(layer, node.m_StateId, machine))
    {
        return;
    }
    const ImVec2 start = GetNodePosition(layer, node);
    const float step = STATE_SIZE.y + GRID_STEP;
    const auto fnIsTaken = [&](const ImVec2& position)
    {
        const auto fnOverlaps = [&](const auto& other)
        {
            return other.m_Id != node.m_StateId && quark::animator::GetNodeMachine(layer, other.m_Id) == machine &&
                std::fabs(other.m_X - position.x) < STATE_SIZE.x && std::fabs(other.m_Y - position.y) < STATE_SIZE.y;
        };
        return std::any_of(layer.m_vStates.begin(), layer.m_vStates.end(), fnOverlaps) ||
            std::any_of(layer.m_vMachines.begin(), layer.m_vMachines.end(), fnOverlaps);
    };
    ImVec2 position = start;
    while (fnIsTaken(position))
    {
        position.y += step;
    }
    SetNodePosition(layer, node, position);
}

void CAnimatorWindow::ShowMachine(int machine)
{
    m_Machine = machine;
    m_TreeState = -1;
    m_vTreePath.clear();
    m_BlendTree.ClearSelection();
    m_MakingTransition = false;
    m_DraggingNode = false;
    m_FramePending = true;
}

void CAnimatorWindow::OpenBlendTree(int stateId, const std::string& motion)
{
    m_TreeState = stateId;
    m_vTreePath = { motion };
    m_BlendTree.ClearSelection();
    m_InspectorActive = true;
}

void CAnimatorWindow::ValidateView(const quark::SAnimatorController& controller, const quark::SAnimatorLayer& layer)
{
    if (m_Machine != quark::animator::ROOT_MACHINE && quark::animator::FindMachine(layer, m_Machine) < 0)
    {
        ShowMachine(quark::animator::ROOT_MACHINE);
    }
    if (m_vTreePath.empty())
    {
        return;
    }
    const int state = quark::animator::FindState(layer, m_TreeState);
    size_t valid = 0;
    if (state >= 0 && layer.m_vStates[static_cast<size_t>(state)].m_Motion == m_vTreePath.front())
    {
        while (valid < m_vTreePath.size())
        {
            const int tree = quark::animator::FindBlendTree(controller, m_vTreePath[valid]);
            if (tree < 0)
            {
                break;
            }
            ++valid;
            const std::vector<quark::SBlendTreeChild>& vChildren =
                controller.m_vBlendTrees[static_cast<size_t>(tree)].m_vChildren;
            if (valid < m_vTreePath.size() &&
                std::none_of(
                    vChildren.begin(), vChildren.end(),
                    [&](const quark::SBlendTreeChild& child)
                    {
                        return child.m_Motion == m_vTreePath[valid];
                    }))
            {
                break;
            }
        }
    }
    m_vTreePath.resize(valid);
}

void CAnimatorWindow::DrawBreadcrumb(const quark::SAnimatorController& controller, const quark::SAnimatorLayer& layer)
{
    int shownMachine = -1;
    size_t shownDepth = m_vTreePath.size();
    for (const int machine : quark::animator::GetMachineChain(layer, m_Machine))
    {
        ImGui::PushID(machine);
        if (machine != quark::animator::ROOT_MACHINE)
        {
            ImGui::SameLine();
            ImGui::TextDisabled(">");
            ImGui::SameLine();
        }
        if (machine == m_Machine && m_vTreePath.empty())
        {
            ImGui::TextUnformatted(GetMachineName(layer, machine).c_str());
        }
        else if (ImGui::TextLink(GetMachineName(layer, machine).c_str()))
        {
            shownMachine = machine;
        }
        ImGui::PopID();
    }
    for (size_t i = 0; i < m_vTreePath.size(); ++i)
    {
        const std::string name =
            i == 0 ? GetNodeName(layer, m_TreeState) : animation_editor::GetMotionName(controller, m_vTreePath[i]);
        ImGui::PushID(m_vTreePath[i].c_str());
        ImGui::SameLine();
        ImGui::TextDisabled(">");
        ImGui::SameLine();
        if (i + 1 == m_vTreePath.size())
        {
            ImGui::TextUnformatted(name.c_str());
        }
        else if (ImGui::TextLink(name.c_str()))
        {
            shownDepth = i + 1;
        }
        ImGui::PopID();
    }
    if (shownMachine >= 0)
    {
        ShowMachine(shownMachine);
        m_Selection = EAnimatorSelection::NONE;
    }
    else if (shownDepth < m_vTreePath.size())
    {
        m_vTreePath.resize(shownDepth);
        m_BlendTree.ClearSelection();
    }
}

void CAnimatorWindow::DrawBlendTree(CEditor& editor, quark::SAnimatorController& controller)
{
    const std::string motion = m_vTreePath.back();
    const std::string opened = m_BlendTree.DrawGraph(editor, m_Source, controller, motion, GetLiveAnimator(editor));
    if (ImGui::IsItemClicked() || !opened.empty())
    {
        m_InspectorActive = true;
        m_InspectorSceneSelection = editor.m_Scene.m_Selected;
        m_InspectorAssetName = editor.m_SelectedAssetName;
    }
    if (!opened.empty())
    {
        m_vTreePath.push_back(opened);
    }
    if (m_Focused && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Delete, false))
    {
        const int tree = quark::animator::FindBlendTree(controller, motion);
        m_BlendTree.DeleteSelected(controller.m_vBlendTrees[static_cast<size_t>(tree)]);
    }
}

void CAnimatorWindow::OpenNode(CEditor& editor, const quark::SAnimatorController& controller, const SNodeRef& node)
{
    const quark::SAnimatorLayer& layer = controller.m_vLayers[static_cast<size_t>(m_Layer)];
    if (node.m_Kind == EAnimatorSelection::MACHINE || node.m_Kind == EAnimatorSelection::PARENT)
    {
        ShowMachine(node.m_Kind == EAnimatorSelection::MACHINE ? node.m_StateId
                                                               : quark::animator::GetNodeMachine(layer, m_Machine));
        Select(editor, EAnimatorSelection::NONE, -1);
        return;
    }
    const int state = quark::animator::FindState(layer, node.m_StateId);
    if (node.m_Kind != EAnimatorSelection::STATE || state < 0)
    {
        return;
    }
    const std::string& motion = layer.m_vStates[static_cast<size_t>(state)].m_Motion;
    if (quark::animator::FindBlendTree(controller, motion) >= 0)
    {
        OpenBlendTree(node.m_StateId, motion);
    }
    else if (!motion.empty())
    {
        editor.m_Ui.m_AnimationWindow.Open(editor, m_Source, motion);
    }
}

void CAnimatorWindow::DrawTargetMenu(quark::SAnimatorLayer& layer)
{
    if (!ImGui::BeginPopup("##AnimatorTargetMenu"))
    {
        return;
    }
    const bool isParent = m_MenuNode.m_Kind == EAnimatorSelection::PARENT;
    int target = -1;
    if (ImGui::BeginMenu(lang.Word("animator_states")))
    {
        for (const quark::SAnimatorState& state : layer.m_vStates)
        {
            if (MapNode(layer, state.m_Id) == m_MenuNode &&
                ImGui::MenuItem(
                    (quark::animator::GetStatePath(layer, state) + "##" + std::to_string(state.m_Id)).c_str()))
            {
                target = state.m_Id;
            }
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(lang.Word("animator_state_machine")))
    {
        for (const quark::SAnimatorStateMachine& machine : layer.m_vMachines)
        {
            if (machine.m_Id != m_Machine && MapNode(layer, machine.m_Id) == m_MenuNode &&
                ImGui::MenuItem((machine.m_Name + "##" + std::to_string(machine.m_Id)).c_str()))
            {
                target = machine.m_Id;
            }
        }
        ImGui::EndMenu();
    }
    if (target >= 0 && !(isParent && m_TransitionSource.m_Kind == EAnimatorSelection::ENTRY))
    {
        const bool isState = quark::animator::FindState(layer, target) >= 0;
        CreateTransition(layer, { isState ? EAnimatorSelection::STATE : EAnimatorSelection::MACHINE, target });
    }
    ImGui::EndPopup();
}

ImVec2 CAnimatorWindow::ToScreen(const ImVec2& graph) const
{
    return Add(m_CanvasOrigin, Scale(graph, m_Zoom));
}

ImVec2 CAnimatorWindow::ToGraph(const ImVec2& screen) const
{
    return Scale(Sub(screen, m_CanvasOrigin), 1.0f / m_Zoom);
}

void CAnimatorWindow::Select(CEditor& editor, EAnimatorSelection kind, int value)
{
    m_Selection = kind;
    m_SelectedState = kind == EAnimatorSelection::STATE || kind == EAnimatorSelection::MACHINE ? value : -1;
    m_SelectedTransition = kind == EAnimatorSelection::TRANSITION ? value : -1;
    m_InspectorActive = kind != EAnimatorSelection::NONE;
    m_InspectorSceneSelection = editor.m_Scene.m_Selected;
    m_InspectorAssetName = editor.m_SelectedAssetName;
}

void CAnimatorWindow::DeleteSelection(quark::SAnimatorController& controller)
{
    quark::SAnimatorLayer& layer = controller.m_vLayers[static_cast<size_t>(m_Layer)];
    if (m_Selection == EAnimatorSelection::STATE)
    {
        quark::animator::RemoveState(layer, m_SelectedState);
    }
    else if (m_Selection == EAnimatorSelection::MACHINE)
    {
        quark::animator::RemoveMachine(layer, m_SelectedState);
    }
    else if (m_Selection == EAnimatorSelection::TRANSITION && m_SelectedTransition >= 0 &&
             m_SelectedTransition < static_cast<int>(layer.m_vTransitions.size()))
    {
        layer.m_vTransitions.erase(layer.m_vTransitions.begin() + m_SelectedTransition);
    }
    else
    {
        return;
    }
    m_Selection = EAnimatorSelection::NONE;
    m_SelectedState = -1;
    m_SelectedTransition = -1;
    m_InspectorActive = false;
}

void CAnimatorWindow::CreateTransition(quark::SAnimatorLayer& layer, const SNodeRef& target)
{
    const bool toState = target.m_Kind == EAnimatorSelection::STATE || target.m_Kind == EAnimatorSelection::MACHINE;
    const bool toExit = target.m_Kind == EAnimatorSelection::EXIT;
    const bool fromMachine = m_TransitionSource.m_Kind == EAnimatorSelection::MACHINE;
    const bool fromState = fromMachine || m_TransitionSource.m_Kind == EAnimatorSelection::STATE;
    if (!(toState || (toExit && fromState)) ||
        layer.m_vTransitions.size() >= static_cast<size_t>(quark::animator::MAX_TRANSITIONS))
    {
        return;
    }
    quark::SAnimatorTransition transition;
    transition.m_From = fromState                                    ? m_TransitionSource.m_StateId
        : m_TransitionSource.m_Kind == EAnimatorSelection::ANY_STATE ? quark::animator::ANY_STATE
                                                                     : quark::animator::ENTRY;
    transition.m_To = toExit ? quark::animator::EXIT : target.m_StateId;
    if (!fromState || fromMachine)
    {
        transition.m_HasExitTime = false;
    }
    if (transition.m_From == quark::animator::ENTRY)
    {
        transition.m_Duration = 0.0f;
        transition.m_Machine = m_Machine;
    }
    layer.m_vTransitions.push_back(std::move(transition));
    m_Selection = EAnimatorSelection::TRANSITION;
    m_SelectedTransition = static_cast<int>(layer.m_vTransitions.size()) - 1;
    m_InspectorActive = true;
}

std::string CAnimatorWindow::GetNodeName(const quark::SAnimatorLayer& layer, int stateId) const
{
    if (stateId == quark::animator::ANY_STATE)
    {
        return lang.Word("any_state");
    }
    if (stateId == quark::animator::ENTRY)
    {
        return lang.Word("animator_entry");
    }
    if (stateId == quark::animator::EXIT)
    {
        return lang.Word("animator_exit");
    }
    const int index = quark::animator::FindState(layer, stateId);
    return index >= 0 ? layer.m_vStates[static_cast<size_t>(index)].m_Name : GetMachineName(layer, stateId);
}

std::string CAnimatorWindow::GetMachineName(const quark::SAnimatorLayer& layer, int machine) const
{
    const int index = quark::animator::FindMachine(layer, machine);
    return index >= 0 ? layer.m_vMachines[static_cast<size_t>(index)].m_Name : layer.m_Name;
}

void CAnimatorWindow::FrameAll(quark::SAnimatorLayer& layer, const ImVec2& size)
{
    ImVec2 min(FLT_MAX, FLT_MAX);
    ImVec2 max(-FLT_MAX, -FLT_MAX);
    for (const SNodeRef& node : GetVisibleNodes(layer))
    {
        const ImVec2 position = GetNodePosition(layer, node);
        const ImVec2 corner = Add(position, GetNodeSize(node));
        min = ImVec2(std::min(min.x, position.x), std::min(min.y, position.y));
        max = ImVec2(std::max(max.x, corner.x), std::max(max.y, corner.y));
    }
    constexpr float PADDING = 40.0f;
    const ImVec2 extent(std::max(max.x - min.x, 1.0f), std::max(max.y - min.y, 1.0f));
    m_Zoom =
        std::clamp(std::min((size.x - PADDING * 2.0f) / extent.x, (size.y - PADDING * 2.0f) / extent.y), 0.4f, 1.0f);
    m_Pan = ImVec2((size.x - extent.x * m_Zoom) * 0.5f - min.x * m_Zoom,
                   (size.y - extent.y * m_Zoom) * 0.5f - min.y * m_Zoom);
}

int CAnimatorWindow::ClampLayer(const quark::SAnimatorController& controller) const
{
    return std::clamp(m_Layer, 0, std::max(0, static_cast<int>(controller.m_vLayers.size()) - 1));
}

void CAnimatorWindow::Commit(CEditor& editor, const quark::SAnimatorController& before,
                             const quark::SAnimatorController& after)
{
    if (after != before)
    {
        editor.m_Ui.m_AnimationUndo.EditController(editor, m_Source, after);
    }
}
