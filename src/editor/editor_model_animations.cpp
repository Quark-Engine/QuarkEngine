#include "editor/editor_model_animations.h"

#include "editor/editor.h"
#include "editor/editor_animation_assets.h"
#include "engine/animation_assets.h"
#include "engine/animation_clip.h"
#include "engine/animator.h"
#include "engine/humanoid.h"
#include "imgui.h"
#include "language_manager.h"

#include <array>
#include <cfloat>
#include <chrono>
#include <cstddef>
#include <exception>
#include <system_error>
#include <utility>

#define lang CLanguageManager::Get()

namespace fs = std::filesystem;

namespace
{
    constexpr size_t MIN_RIG_BONES = 3;
    constexpr float STATE_X = 300.0f;
    constexpr float STATE_Y = 120.0f;
    constexpr float STATE_STEP = 60.0f;
} // anonymous

void CModelAnimationInspector::Draw(CEditor& editor, const fs::path& path)
{
    Load(editor, path);
    if (m_ModelFuture.valid())
    {
        ImGui::SeparatorText(lang.Word("asset_type_animations"));
        ImGui::TextDisabled("%s", lang.Word("model_animations_loading"));
        return;
    }
    DrawRig(path);
    const std::vector<quark::SSkeletonClip>& vClips = quark::CSkeletonClips::Get().GetModel(m_ModelPath).m_vClips;
    if (vClips.empty())
    {
        return;
    }
    ImGui::SeparatorText(lang.Word("asset_type_animations"));
    if (ImGui::BeginTable("##ModelAnimations", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg))
    {
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Length", ImGuiTableColumnFlags_WidthFixed);
        ImGui::TableSetupColumn("Create", ImGuiTableColumnFlags_WidthFixed);
        for (size_t i = 0; i < vClips.size(); ++i)
        {
            const quark::SSkeletonClip& clip = vClips[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(clip.m_Name.c_str());
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%.2f s", clip.m_Duration);
            ImGui::TableNextColumn();
            if (ImGui::Button(lang.Word("create")))
            {
                CreateClip(editor, path, clip);
            }
            ImGui::SetItemTooltip("%s", lang.Word("animation_new_clip"));
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (ImGui::Button(lang.Word("model_create_controller"), ImVec2(-FLT_MIN, 0.0f)))
    {
        CreateController(editor, path, vClips);
    }
    ImGui::SetItemTooltip("%s", lang.Word("model_create_controller_hint"));
}

void CModelAnimationInspector::Load(CEditor& editor, const fs::path& path)
{
    const std::string modelPath = animation_editor::ToProjectPath(editor, path);
    if (m_ModelPath != modelPath)
    {
        m_ModelPath = modelPath;
        m_ModelFuture = {};
        m_RigSettings = quark::CAvatars::LoadSettings(path.string());
    }
    if (!m_ModelFuture.valid() && !quark::CSkeletonClips::Get().IsLoaded(modelPath))
    {
        m_ModelFuture = editor.m_CpuTaskPool.Submit("Read model animations",
                                                    [filePath = path.string()]()
                                                    {
                                                        return quark::CSkeletonClips::Load(filePath);
                                                    });
    }
    if (!m_ModelFuture.valid() || m_ModelFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
    {
        return;
    }
    quark::SSkeletonModel model;
    try
    {
        model = m_ModelFuture.get();
    }
    catch (const std::exception& exception)
    {
        TraceLog(LogLevel::Error, "ASSETS", TextFormat("Failed to read model animations: %s", exception.what()));
    }
    quark::CSkeletonClips::Get().SetModel(modelPath, std::move(model));
}

void CModelAnimationInspector::DrawRig(const fs::path& path)
{
    const quark::SSkeletonRig& rig = quark::CSkeletonClips::Get().GetModel(m_ModelPath).m_Rig;
    if (rig.m_vBones.size() < MIN_RIG_BONES)
    {
        return;
    }
    ImGui::SeparatorText(lang.Word("rig"));
    const std::array<const char*, 3> apTypes = { lang.Word("auto"), lang.Word("rig_generic"),
                                                 lang.Word("rig_humanoid") };
    int type = static_cast<int>(m_RigSettings.m_Type);
    bool isChanged = false;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(lang.Word("rig_animation_type"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::Combo("##RigType", &type, apTypes.data(), static_cast<int>(apTypes.size())))
    {
        m_RigSettings.m_Type = static_cast<quark::ERigType>(type);
        isChanged = true;
    }
    if (m_RigSettings.m_Type != quark::ERigType::GENERIC)
    {
        isChanged = DrawBones(quark::CAvatars::Get().GetAvatar(m_ModelPath, rig)) || isChanged;
    }
    if (!isChanged)
    {
        return;
    }
    if (!quark::CAvatars::SaveSettings(path.string(), m_RigSettings))
    {
        TraceLog(LogLevel::Error, "ASSETS", TextFormat("Failed to save %s.meta", path.string().c_str()));
    }
    quark::CAvatars::Get().Invalidate();
}

bool CModelAnimationInspector::DrawBones(const quark::SAvatar& avatar)
{
    std::string missing;
    int mapped = 0;
    for (size_t i = 0; i < quark::HUMAN_BONE_COUNT; ++i)
    {
        const quark::EHumanBone bone = static_cast<quark::EHumanBone>(i);
        mapped += avatar.GetBone(bone) >= 0 ? 1 : 0;
        if (avatar.GetBone(bone) < 0 && quark::humanoid::IsRequired(bone))
        {
            missing += (missing.empty() ? "" : ", ") + std::string(quark::humanoid::GetBoneName(bone));
        }
    }
    if (avatar.m_IsValid)
    {
        ImGui::TextDisabled(lang.Word("rig_status_human"), mapped);
    }
    else if (missing.empty())
    {
        ImGui::TextWrapped("%s", lang.Word("rig_status_order"));
    }
    else
    {
        ImGui::TextWrapped(lang.Word("rig_status_missing"), missing.c_str());
    }
    if (!ImGui::TreeNodeEx("##RigBones", ImGuiTreeNodeFlags_SpanAvailWidth, "%s", lang.Word("rig_bones")))
    {
        return false;
    }
    bool isChanged = false;
    if (ImGui::Button(lang.Word("rig_automap"), ImVec2(-FLT_MIN, 0.0f)))
    {
        m_RigSettings.m_BoneNames.clear();
        isChanged = true;
    }
    if (ImGui::BeginTable("##RigBoneTable", 2, ImGuiTableFlags_SizingStretchSame))
    {
        for (size_t i = 0; i < quark::HUMAN_BONE_COUNT; ++i)
        {
            const quark::EHumanBone bone = static_cast<quark::EHumanBone>(i);
            const char* pName = quark::humanoid::GetBoneName(bone);
            const int current = avatar.GetBone(bone);
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%s%s", pName, quark::humanoid::IsRequired(bone) ? " *" : "");
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-FLT_MIN);
            const char* pPreview =
                current >= 0 ? avatar.m_Rig.m_vBones[static_cast<size_t>(current)].c_str() : lang.Word("none");
            if (ImGui::BeginCombo("##Bone", pPreview))
            {
                if (ImGui::Selectable(lang.Word("none"), current < 0))
                {
                    m_RigSettings.m_BoneNames[pName] = "";
                    isChanged = true;
                }
                for (size_t candidate = 0; candidate < avatar.m_Rig.m_vBones.size(); ++candidate)
                {
                    const std::string& name = avatar.m_Rig.m_vBones[candidate];
                    ImGui::PushID(static_cast<int>(candidate));
                    if (ImGui::Selectable(name.c_str(), static_cast<int>(candidate) == current))
                    {
                        m_RigSettings.m_BoneNames[pName] = name;
                        isChanged = true;
                    }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::TreePop();
    return isChanged;
}

std::string CModelAnimationInspector::CreateClip(CEditor& editor, const fs::path& path,
                                                 const quark::SSkeletonClip& clip) const
{
    const std::string stem = animation_editor::SanitizeFileStem(path.stem().string() + "_" + clip.m_Name);
    fs::path clipPath = path.parent_path() / (stem + animation_editor::CLIP_EXTENSION);
    std::error_code error;
    if (fs::exists(clipPath, error))
    {
        const std::string existingPath = animation_editor::ToProjectPath(editor, clipPath);
        const quark::SAnimationClip* pExisting = quark::CAnimationAssets::Get().GetClip(existingPath);
        if (pExisting && pExisting->m_ModelPath == m_ModelPath && pExisting->m_ModelAnimation == clip.m_Name)
        {
            return existingPath;
        }
        clipPath = animation_editor::UniquePath(path.parent_path(), stem, animation_editor::CLIP_EXTENSION);
    }
    quark::SAnimationClip asset;
    asset.m_ModelPath = m_ModelPath;
    asset.m_ModelAnimation = clip.m_Name;
    asset.m_ModelDuration = clip.m_Duration;
    std::string projectPath;
    animation_editor::CreateClipAsset(editor, clipPath, asset, projectPath);
    return projectPath;
}

void CModelAnimationInspector::CreateController(CEditor& editor, const fs::path& path,
                                                const std::vector<quark::SSkeletonClip>& vClips) const
{
    quark::SAnimatorController controller;
    quark::SAnimatorLayer& layer = controller.m_vLayers.front();
    for (const quark::SSkeletonClip& clip : vClips)
    {
        const std::string clipPath = CreateClip(editor, path, clip);
        if (clipPath.empty())
        {
            return;
        }
        const float y = STATE_Y + STATE_STEP * static_cast<float>(layer.m_vStates.size());
        quark::animator::AddState(layer, clip.m_Name, clipPath, STATE_X, y);
    }
    std::string controllerPath;
    animation_editor::CreateControllerAsset(
        editor,
        animation_editor::UniquePath(path.parent_path(), path.stem().string(), animation_editor::CONTROLLER_EXTENSION),
        controller, controllerPath);
}
