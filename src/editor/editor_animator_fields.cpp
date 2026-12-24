#include "editor/editor_animator_fields.h"

#include "editor/editor.h"
#include "editor/editor_animation_assets.h"
#include "engine/animation_assets.h"
#include "engine/animator.h"
#include "imgui.h"
#include "language_manager.h"

#include <array>
#include <cfloat>
#include <cstddef>
#include <filesystem>
#include <string>

#define lang CLanguageManager::Get()

void CAnimatorFields::GridLabel(const char* pLabel)
{
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(pLabel);
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
}

bool CAnimatorFields::BeginGrid(const char* pId)
{
    if (!ImGui::BeginTable(pId, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoBordersInBody))
    {
        return false;
    }
    ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch, 0.45f);
    ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.55f);
    return true;
}

bool CAnimatorFields::InputString(const char* pId, std::string& value, const char* pHint)
{
    std::array<char, 256> aBuffer = {};
    const size_t copied = value.copy(aBuffer.data(), aBuffer.size() - 1);
    aBuffer[copied] = '\0';
    const bool changed = pHint ? ImGui::InputTextWithHint(pId, pHint, aBuffer.data(), aBuffer.size())
                               : ImGui::InputText(pId, aBuffer.data(), aBuffer.size());
    if (changed)
    {
        value = aBuffer.data();
    }
    return changed;
}

bool CAnimatorFields::ParameterCombo(const char* pId, const quark::SAnimatorController& controller, std::string& name,
                                     bool floatsOnly)
{
    bool changed = false;
    if (ImGui::BeginCombo(pId, name.empty() ? lang.Word("none") : name.c_str()))
    {
        for (const quark::SAnimatorParameter& parameter : controller.m_vParameters)
        {
            if (floatsOnly && parameter.m_Type != quark::EAnimatorParameterType::FLOAT)
            {
                continue;
            }
            if (ImGui::Selectable(parameter.m_Name.c_str(), parameter.m_Name == name))
            {
                name = parameter.m_Name;
                changed = true;
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

bool CAnimatorFields::IsDraggedClip(const CEditor& editor, std::filesystem::path& outPath)
{
    outPath = editor.m_Ui.m_AssetBrowser.m_Drag.m_FilePath;
    return editor.m_Ui.m_Layout.m_FileDragging && !outPath.empty() &&
        quark::CAnimationAssets::IsClipPath(outPath.string());
}

bool CAnimatorFields::DrawMotion(CEditor& editor, quark::SAnimatorController& controller, std::string& motion)
{
    bool changed = false;
    const std::string preview = motion.empty() ? std::string(lang.Word("animator_none_motion"))
                                               : animation_editor::GetMotionName(controller, motion);
    if (ImGui::BeginCombo("##Motion", preview.c_str(), ImGuiComboFlags_HeightLarge))
    {
        if (ImGui::IsWindowAppearing())
        {
            animation_editor::ListProjectAssets(editor, animation_editor::CLIP_EXTENSION, m_vClipPaths);
        }
        if (ImGui::Selectable(lang.Word("animator_none_motion"), motion.empty()))
        {
            motion.clear();
            changed = true;
        }
        if (ImGui::Selectable(lang.Word("animator_new_blend_tree"), false))
        {
            motion = quark::animator::AddBlendTree(controller);
            changed = true;
        }
        for (size_t i = 0; i < controller.m_vEmbeddedClips.size(); ++i)
        {
            const std::string embedded = quark::animator::EmbeddedMotion(static_cast<int>(i));
            const std::string label =
                controller.m_vEmbeddedClips[i].m_Name + " (" + lang.Word("animator_embedded") + ")##" + embedded;
            if (ImGui::Selectable(label.c_str(), motion == embedded))
            {
                motion = embedded;
                changed = true;
            }
        }
        if (!m_vClipPaths.empty())
        {
            ImGui::Separator();
        }
        for (const std::string& path : m_vClipPaths)
        {
            const std::string label = std::filesystem::path(path).stem().string() + "##" + path;
            if (ImGui::Selectable(label.c_str(), motion == path))
            {
                motion = path;
                changed = true;
            }
            ImGui::SetItemTooltip("%s", path.c_str());
        }
        ImGui::EndCombo();
    }
    std::filesystem::path dragged;
    if (IsDraggedClip(editor, dragged) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
    {
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                            ImGui::GetColorU32(ImGuiCol_DragDropTarget), 0.0f, 2.0f);
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        {
            motion = animation_editor::ToProjectPath(editor, dragged);
            changed = true;
        }
    }
    return changed;
}
