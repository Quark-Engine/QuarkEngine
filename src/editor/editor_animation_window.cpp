#include "editor/editor_animation_window.h"

#include "assets/asset_references.h"
#include "component.h"
#include "editor/editor.h"
#include "editor/editor_animation_undo.h"
#include "engine/animation_assets.h"
#include "engine/animation_bindings.h"
#include "engine/animator.h"
#include "engine/skeletal_animation.h"
#include "engine/sprite_system.h"
#include "entity.h"
#include "language_manager.h"
#include "qcImGui.h"
#include "scene.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cfloat>
#include <cmath>
#include <filesystem>
#include <memory>

#define lang CLanguageManager::Get()

namespace
{
    constexpr int SUMMARY_ROW = -2;
    constexpr int SPRITE_ROW = SAnimationKeySelection::SPRITE_ROW;
    constexpr float ROW_HEIGHT = 22.0f;
    constexpr float PROPERTY_WIDTH = 290.0f;
    constexpr float RULER_HEIGHT = 20.0f;
    constexpr float EVENT_HEIGHT = 18.0f;
    constexpr float KEY_SIZE = 5.0f;
    constexpr float PLAYHEAD_GRAB = 6.0f;
    constexpr float PLAYHEAD_WIDTH = 2.0f;
    constexpr float EDGE_SCROLL_SPEED = 8.0f;
    constexpr float TIME_EPSILON = 0.0001f;
    constexpr float MIN_PIXELS_PER_SECOND = 20.0f;
    constexpr float MAX_PIXELS_PER_SECOND = 4000.0f;
    const ImU32 COLOR_TIMELINE = IM_COL32(44, 44, 44, 255);
    const ImU32 COLOR_ROW_ALT = IM_COL32(50, 50, 50, 255);
    const ImU32 COLOR_TICK = IM_COL32(90, 90, 90, 255);
    const ImU32 COLOR_KEY = IM_COL32(200, 200, 200, 255);
    const ImU32 COLOR_KEY_SELECTED = IM_COL32(90, 165, 255, 255);
    const ImU32 COLOR_CURSOR = IM_COL32(70, 160, 255, 255);
    const ImU32 COLOR_RECORD = IM_COL32(235, 60, 60, 255);
    const ImU32 COLOR_CLIP_END = IM_COL32(20, 20, 20, 110);

    enum class EToolIcon
    {
        FIRST,
        PREVIOUS,
        PLAY,
        PAUSE,
        NEXT,
        LAST,
        RECORD
    };

    ImU32 CurveColor(quark::EAnimationProperty property)
    {
        switch (property)
        {
            case quark::EAnimationProperty::POSITION_X:
            case quark::EAnimationProperty::ROTATION_X:
            case quark::EAnimationProperty::SCALE_X:
            case quark::EAnimationProperty::SPRITE_COLOR_R:
            case quark::EAnimationProperty::LIGHT_2D_COLOR_R:
                return IM_COL32(230, 90, 90, 255);
            case quark::EAnimationProperty::POSITION_Y:
            case quark::EAnimationProperty::ROTATION_Y:
            case quark::EAnimationProperty::SCALE_Y:
            case quark::EAnimationProperty::SPRITE_COLOR_G:
            case quark::EAnimationProperty::LIGHT_2D_COLOR_G:
                return IM_COL32(110, 210, 90, 255);
            case quark::EAnimationProperty::POSITION_Z:
            case quark::EAnimationProperty::ROTATION_Z:
            case quark::EAnimationProperty::SCALE_Z:
            case quark::EAnimationProperty::SPRITE_COLOR_B:
            case quark::EAnimationProperty::LIGHT_2D_COLOR_B:
                return IM_COL32(90, 150, 240, 255);
            default:
                return IM_COL32(230, 200, 90, 255);
        }
    }

    bool ToolButton(const char* pId, EToolIcon icon, bool active)
    {
        const float size = ImGui::GetFrameHeight();
        if (active)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        }
        const bool pressed = ImGui::Button(pId, ImVec2(size, size));
        if (active)
        {
            ImGui::PopStyleColor();
        }
        ImDrawList* pDraw = ImGui::GetWindowDrawList();
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 center(min.x + size * 0.5f, min.y + size * 0.5f);
        const float half = size * 0.22f;
        const ImU32 color = icon == EToolIcon::RECORD ? COLOR_RECORD : ImGui::GetColorU32(ImGuiCol_Text);
        const auto triangle = [&](float direction, float offset)
        {
            pDraw->AddTriangleFilled(ImVec2(center.x + offset - half * direction, center.y - half),
                                     ImVec2(center.x + offset - half * direction, center.y + half),
                                     ImVec2(center.x + offset + half * direction, center.y), color);
        };
        const auto bar = [&](float x)
        {
            pDraw->AddRectFilled(ImVec2(x - 1.0f, center.y - half), ImVec2(x + 1.0f, center.y + half), color);
        };
        switch (icon)
        {
            case EToolIcon::FIRST:
                bar(center.x - half - 1.0f);
                triangle(-1.0f, 1.0f);
                break;
            case EToolIcon::PREVIOUS:
                triangle(-1.0f, -1.0f);
                bar(center.x + half + 1.0f);
                break;
            case EToolIcon::PLAY:
                triangle(1.0f, 0.0f);
                break;
            case EToolIcon::PAUSE:
                pDraw->AddRectFilled(ImVec2(center.x - half, center.y - half),
                                     ImVec2(center.x - half * 0.3f, center.y + half), color);
                pDraw->AddRectFilled(ImVec2(center.x + half * 0.3f, center.y - half),
                                     ImVec2(center.x + half, center.y + half), color);
                break;
            case EToolIcon::NEXT:
                bar(center.x - half - 1.0f);
                triangle(1.0f, 1.0f);
                break;
            case EToolIcon::LAST:
                triangle(1.0f, -1.0f);
                bar(center.x + half + 1.0f);
                break;
            case EToolIcon::RECORD:
                pDraw->AddCircleFilled(center, half, color);
                break;
        }
        return pressed;
    }

    void DrawDiamond(ImDrawList* pDraw, const ImVec2& center, float size, ImU32 color)
    {
        pDraw->AddQuadFilled(ImVec2(center.x, center.y - size), ImVec2(center.x + size, center.y),
                             ImVec2(center.x, center.y + size), ImVec2(center.x - size, center.y), color);
        pDraw->AddQuad(ImVec2(center.x, center.y - size), ImVec2(center.x + size, center.y),
                       ImVec2(center.x, center.y + size), ImVec2(center.x - size, center.y), IM_COL32(20, 20, 20, 255));
    }

    void DrawSprite(ImDrawList* pDraw, const std::string& sheet, int index, const ImVec2& min, const ImVec2& max)
    {
        const quark::SSprite sprite = quark::CSpriteSystem::Get().GetSprite(sheet, index);
        const ImTextureID textureId = sprite.m_IsValid ? QcImGuiGetTextureId(&sprite.m_Texture) : ImTextureID_Invalid;
        if (textureId == ImTextureID_Invalid || sprite.m_Texture.width <= 0 || sprite.m_Texture.height <= 0)
        {
            return;
        }
        const float width = static_cast<float>(sprite.m_Texture.width);
        const float height = static_cast<float>(sprite.m_Texture.height);
        const ImVec2 uvMin(sprite.m_Source.x / width, sprite.m_Source.y / height);
        const ImVec2 uvMax(uvMin.x + sprite.m_Source.width / width, uvMin.y + sprite.m_Source.height / height);
        pDraw->AddImage(ImTextureRef(textureId), min, max, uvMin, uvMax);
    }

    bool InputString(const char* pId, std::string& value)
    {
        std::array<char, 256> aBuffer = {};
        const size_t copied = value.copy(aBuffer.data(), aBuffer.size() - 1);
        aBuffer[copied] = '\0';
        if (!ImGui::InputText(pId, aBuffer.data(), aBuffer.size()))
        {
            return false;
        }
        value = aBuffer.data();
        return true;
    }

    std::string PropertyLabel(const std::string& path, quark::EAnimationProperty property)
    {
        const std::string label = std::string(quark::animation_clip::GetPropertyComponent(property)) + "." +
            quark::animation_clip::GetPropertyName(property);
        return path.empty() ? label : path + " : " + label;
    }

    std::string SpriteLabel(const std::string& path)
    {
        return path.empty() ? std::string("Sprite Renderer.sprite") : path + " : Sprite Renderer.sprite";
    }

    std::string FormatTime(float time, float sampleRate)
    {
        const int rate = std::max(1, static_cast<int>(std::lround(sampleRate)));
        const int frame = static_cast<int>(std::lround(time * sampleRate));
        const int digits = rate >= 100 ? 3 : 2;
        char aBuffer[32] = {};
        std::snprintf(aBuffer, sizeof(aBuffer), "%d:%0*d", frame / rate, digits, frame % rate);
        return aBuffer;
    }

    float ClipEnd(const quark::SAnimationClip& clip)
    {
        const float length = quark::animation_clip::GetLength(clip);
        return length > 0.0f ? length : 1.0f;
    }

    void InsertKey(quark::SAnimationCurve& curve, quark::SAnimationKey key)
    {
        std::erase_if(curve.m_vKeys,
                      [&key](const quark::SAnimationKey& existing)
                      {
                          return std::fabs(existing.m_Time - key.m_Time) < TIME_EPSILON;
                      });
        curve.m_vKeys.push_back(key);
        std::sort(curve.m_vKeys.begin(), curve.m_vKeys.end(),
                  [](const quark::SAnimationKey& left, const quark::SAnimationKey& right)
                  {
                      return left.m_Time < right.m_Time;
                  });
    }

    void InsertSpriteKey(quark::SAnimationClip& clip, quark::SSpriteKey key)
    {
        std::erase_if(clip.m_vSpriteKeys,
                      [&key](const quark::SSpriteKey& existing)
                      {
                          return std::fabs(existing.m_Time - key.m_Time) < TIME_EPSILON;
                      });
        clip.m_vSpriteKeys.push_back(key);
        std::sort(clip.m_vSpriteKeys.begin(), clip.m_vSpriteKeys.end(),
                  [](const quark::SSpriteKey& left, const quark::SSpriteKey& right)
                  {
                      return left.m_Time < right.m_Time;
                  });
    }
} // anonymous

void CAnimationWindow::Open(CEditor& editor, const SAnimatorSource& source, const std::string& motion)
{
    m_Source = source;
    m_Motion = motion;
    if (source.m_EntityId >= 0)
    {
        m_EntityId = source.m_EntityId;
    }
    m_vSelection.clear();
    m_SelectedEvent = -1;
    m_Visible = true;
    m_FocusPending = true;
    editor.RequestSceneRedraw();
}

void CAnimationWindow::OpenClipAsset(CEditor& editor, const std::string& path)
{
    const CEntity* pEntity = editor.m_Scene.GetSelected();
    if (pEntity && pEntity->Get<CAnimatorComponent>())
    {
        const SAnimatorSource source = animation_editor::SourceForEntity(editor, pEntity->m_Id);
        const quark::SAnimatorController* pController = animation_editor::GetController(editor, source);
        std::vector<std::string> vMotions;
        if (pController)
        {
            animation_editor::CollectMotions(*pController, vMotions);
        }
        if (std::find(vMotions.begin(), vMotions.end(), path) != vMotions.end())
        {
            m_EntityId = pEntity->m_Id;
            Open(editor, source, path);
            return;
        }
    }
    m_EntityId = -1;
    Open(editor, SAnimatorSource{}, path);
}

void CAnimationWindow::UpdateReferences(const CAssetReferences& references)
{
    references.UpdateReference(m_Source.m_ControllerPath);
    references.UpdateReference(m_Motion);
}

void CAnimationWindow::Draw(CEditor& editor)
{
    m_Focused = false;
    if (!m_Visible)
    {
        if (editor.m_Ui.m_AnimatorPreview.IsActive())
        {
            editor.m_Ui.m_AnimatorPreview.Stop(editor);
        }
        m_Previewing = false;
        return;
    }
    FollowSelection(editor);
    ImGui::SetNextWindowSize(ImVec2(900.0f, 360.0f), ImGuiCond_FirstUseEver);
    if (editor.m_Ui.m_Layout.m_BottomDockId != 0)
    {
        ImGui::SetNextWindowDockID(editor.m_Ui.m_Layout.m_BottomDockId, ImGuiCond_FirstUseEver);
    }
    if (m_FocusPending)
    {
        ImGui::SetNextWindowFocus();
        m_FocusPending = false;
    }
    const std::string title = std::string(lang.Word("animation")) + "###AnimationWindow";
    const bool open = ImGui::Begin(title.c_str(), &m_Visible);
    if (!open)
    {
        ImGui::End();
        return;
    }
    m_Focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    const quark::SAnimationClip* pClip = GetClip(editor);
    if (!pClip)
    {
        DrawEmptyState(editor);
        DrawCreatePopup(editor);
        ImGui::End();
        SyncPreview(editor);
        return;
    }
    const quark::SAnimationClip before = *pClip;
    quark::SAnimationClip clip = before;
    DrawToolbar(editor, clip);
    DrawBody(editor, clip);
    DrawCreatePopup(editor);
    ImGui::End();
    Commit(editor, before, clip);
    SyncPreview(editor);
}

bool CAnimationWindow::DrawAssetInspector(CEditor& editor)
{
    if (editor.m_SelectedAssetName.empty())
    {
        return false;
    }
    const std::filesystem::path path = editor.GetSelectedAssetPath();
    const std::string projectPath = animation_editor::ToProjectPath(editor, path);
    if (quark::CAnimationAssets::IsControllerPath(projectPath))
    {
        ImGui::SeparatorText(path.stem().string().c_str());
        const quark::SAnimatorController* pController = quark::CAnimationAssets::Get().GetController(projectPath);
        if (!pController)
        {
            ImGui::TextDisabled("%s", lang.Word("animation_asset_unreadable"));
            return true;
        }
        ImGui::Text("%s: %d", lang.Word("layers"), static_cast<int>(pController->m_vLayers.size()));
        ImGui::Text("%s: %d", lang.Word("parameters"), static_cast<int>(pController->m_vParameters.size()));
        if (ImGui::Button(lang.Word("animator_open"), ImVec2(-FLT_MIN, 0.0f)))
        {
            editor.m_Ui.m_AnimatorWindow.Open(editor, SAnimatorSource{ projectPath, -1 });
        }
        return true;
    }
    if (!quark::CAnimationAssets::IsClipPath(projectPath))
    {
        return false;
    }
    ImGui::SeparatorText(path.stem().string().c_str());
    const quark::SAnimationClip* pClip = quark::CAnimationAssets::Get().GetClip(projectPath);
    if (!pClip)
    {
        ImGui::TextDisabled("%s", lang.Word("animation_asset_unreadable"));
        return true;
    }
    quark::SAnimationClip clip = *pClip;
    if (ImGui::BeginTable("##ClipAsset", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoBordersInBody))
    {
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch, 0.45f);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.55f);
        const auto label = [](const char* pText)
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(pText);
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-FLT_MIN);
        };
        if (quark::skeletal_animation::IsSkeletonClip(clip))
        {
            label(lang.Word("model"));
            ImGui::TextUnformatted(std::filesystem::path(clip.m_ModelPath).filename().string().c_str());
            ImGui::SetItemTooltip("%s", clip.m_ModelPath.c_str());
            label(lang.Word("animation"));
            ImGui::TextUnformatted(clip.m_ModelAnimation.c_str());
            label(lang.Word("root_bake_rotation"));
            ImGui::Checkbox("##BakeRootRotation", &clip.m_BakeRootRotation);
            ImGui::SetItemTooltip("%s", lang.Word("root_bake_hint"));
            label(lang.Word("root_bake_position_y"));
            ImGui::Checkbox("##BakeRootPositionY", &clip.m_BakeRootPositionY);
            ImGui::SetItemTooltip("%s", lang.Word("root_bake_hint"));
            label(lang.Word("root_bake_position_xz"));
            ImGui::Checkbox("##BakeRootPositionXz", &clip.m_BakeRootPositionXz);
            ImGui::SetItemTooltip("%s", lang.Word("root_bake_hint"));
        }
        label(lang.Word("animation_loop_time"));
        ImGui::Checkbox("##LoopTime", &clip.m_LoopTime);
        label(lang.Word("animator_cycle_offset"));
        ImGui::BeginDisabled(!clip.m_LoopTime);
        ImGui::DragFloat("##CycleOffset", &clip.m_CycleOffset, 0.01f, 0.0f, 1.0f, "%.2f");
        ImGui::EndDisabled();
        label(lang.Word("animation_samples"));
        ImGui::DragFloat("##SampleRate", &clip.m_SampleRate, 0.1f, quark::animation_clip::MIN_SAMPLE_RATE,
                         quark::animation_clip::MAX_SAMPLE_RATE, "%g");
        label(lang.Word("animation_length"));
        ImGui::Text("%.3f s", quark::animation_clip::GetLength(clip));
        ImGui::EndTable();
    }
    ImGui::TextDisabled("%s: %d   %s: %d   %s: %d", lang.Word("animation_curves"),
                        static_cast<int>(clip.m_vCurves.size()), lang.Word("sprite"),
                        static_cast<int>(clip.m_vSpriteKeys.size()), lang.Word("animation_events"),
                        static_cast<int>(clip.m_vEvents.size()));
    if (ImGui::Button(lang.Word("animation_open_window"), ImVec2(-FLT_MIN, 0.0f)))
    {
        OpenClipAsset(editor, projectPath);
    }
    if (clip != *pClip)
    {
        editor.m_Ui.m_AnimationUndo.EditClip(editor, projectPath, clip);
    }
    return true;
}

void CAnimationWindow::FollowSelection(CEditor& editor)
{
    const int selected = editor.m_Scene.m_Selected;
    if (selected < 0 || selected >= static_cast<int>(editor.m_Scene.m_vEntities.size()))
    {
        return;
    }
    int current = selected;
    while (current >= 0)
    {
        const CEntity& entity = editor.m_Scene.m_vEntities[static_cast<size_t>(current)];
        if (entity.Get<CAnimatorComponent>())
        {
            break;
        }
        current = editor.m_Scene.FindEntityIndexById(entity.m_ParentId);
    }
    if (current < 0)
    {
        if (m_EntityId >= 0 || !m_Source.m_ControllerPath.empty() || m_Source.m_EntityId >= 0)
        {
            m_EntityId = -1;
            m_Source = {};
            m_Motion.clear();
            m_vSelection.clear();
        }
        return;
    }
    const int entityId = editor.m_Scene.m_vEntities[static_cast<size_t>(current)].m_Id;
    const SAnimatorSource source = animation_editor::SourceForEntity(editor, entityId);
    const quark::SAnimatorController* pController = animation_editor::GetController(editor, source);
    animation_editor::CollectMotions(pController ? *pController : quark::SAnimatorController{}, m_vMotions);
    const bool changed = entityId != m_EntityId || !(source == m_Source);
    m_EntityId = entityId;
    m_Source = source;
    if (changed || std::find(m_vMotions.begin(), m_vMotions.end(), m_Motion) == m_vMotions.end())
    {
        std::string motion;
        if (pController && !pController->m_vLayers.empty())
        {
            const quark::SAnimatorLayer& layer = pController->m_vLayers.front();
            const int index = quark::animator::FindState(layer, layer.m_DefaultState);
            motion = index >= 0 ? layer.m_vStates[static_cast<size_t>(index)].m_Motion : "";
            motion = quark::blend_tree::ParseMotion(motion) < 0 ? motion : "";
        }
        if (motion.empty() && !m_vMotions.empty())
        {
            motion = m_vMotions.front();
        }
        if (motion != m_Motion)
        {
            m_Motion = motion;
            m_vSelection.clear();
            m_SelectedEvent = -1;
        }
    }
}

void CAnimationWindow::SyncPreview(CEditor& editor)
{
    CAnimatorPreview& preview = editor.m_Ui.m_AnimatorPreview;
    const bool wanted = m_Visible && m_Previewing && m_EntityId >= 0 && !editor.m_IsPlaying && GetClip(editor);
    if (!wanted)
    {
        if (preview.IsActive())
        {
            preview.Stop(editor);
        }
        m_Previewing = m_Previewing && !editor.m_IsPlaying && m_EntityId >= 0;
        return;
    }
    if (preview.GetEntityId() != m_EntityId && !preview.Start(editor, m_EntityId))
    {
        m_Previewing = false;
        return;
    }
    preview.SetClip(editor, m_Source, m_Motion);
    if (preview.IsPlaying())
    {
        m_Time = preview.GetTime();
    }
    else
    {
        preview.SetTime(m_Time);
    }
}

const quark::SAnimationClip* CAnimationWindow::GetClip(CEditor& editor) const
{
    if (m_Motion.empty())
    {
        return nullptr;
    }
    if (m_Source.m_ControllerPath.empty() && m_Source.m_EntityId < 0)
    {
        return animation_editor::IsEmbeddedMotion(m_Motion) ? nullptr
                                                            : quark::CAnimationAssets::Get().GetClip(m_Motion);
    }
    const quark::SAnimatorController* pController = animation_editor::GetController(editor, m_Source);
    return pController ? animation_editor::ResolveMotion(*pController, m_Motion) : nullptr;
}

int CAnimationWindow::GetRootIndex(CEditor& editor) const
{
    return m_EntityId >= 0 ? editor.m_Scene.FindEntityIndexById(m_EntityId) : -1;
}

std::string CAnimationWindow::GetSpriteSheet(CEditor& editor, const quark::SAnimationClip& clip,
                                             const quark::SSpriteKey* pKey) const
{
    if (pKey && !pKey->m_Sprite.empty())
    {
        return pKey->m_Sprite;
    }
    const int target = quark::animation_bindings::ResolvePath(editor.m_Scene, GetRootIndex(editor), clip.m_SpritePath);
    if (target < 0)
    {
        return "";
    }
    const CSpriteRendererComponent* pRenderer =
        editor.m_Scene.m_vEntities[static_cast<size_t>(target)].Get<CSpriteRendererComponent>();
    return pRenderer ? pRenderer->m_Sprite : "";
}

void CAnimationWindow::DrawEmptyState(CEditor& editor)
{
    const CEntity* pEntity = editor.m_Scene.GetSelected();
    if (!pEntity)
    {
        ImGui::TextDisabled("%s", lang.Word("animation_select_entity"));
        return;
    }
    ImGui::PushTextWrapPos(0.0f);
    if (m_EntityId >= 0)
    {
        ImGui::TextDisabled(lang.Word("animation_create_clip_hint"), pEntity->m_Name.c_str());
    }
    else
    {
        ImGui::TextDisabled(lang.Word("animation_create_animator_hint"), pEntity->m_Name.c_str());
    }
    ImGui::PopTextWrapPos();
    if (ImGui::Button(lang.Word("create")))
    {
        m_CreateForEntity = m_EntityId < 0;
        const std::string name = m_CreateForEntity ? pEntity->m_Name : std::string("New Animation");
        std::snprintf(m_aNewClipName, sizeof(m_aNewClipName), "%s", name.c_str());
        m_OpenCreatePopup = true;
    }
}

void CAnimationWindow::DrawCreatePopup(CEditor& editor)
{
    if (m_OpenCreatePopup)
    {
        ImGui::OpenPopup("##CreateClip");
        m_OpenCreatePopup = false;
    }
    if (!ImGui::BeginPopup("##CreateClip"))
    {
        return;
    }
    ImGui::TextUnformatted(lang.Word("animation_create_new_clip"));
    if (ImGui::IsWindowAppearing())
    {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(260.0f);
    const bool submitted = ImGui::InputText("##ClipName", m_aNewClipName, IM_ARRAYSIZE(m_aNewClipName),
                                            ImGuiInputTextFlags_EnterReturnsTrue);
    if ((ImGui::Button(lang.Word("ok")) || submitted) && m_aNewClipName[0] != '\0')
    {
        const std::filesystem::path folder = animation_editor::GetAssetFolder(editor);
        quark::SAnimationClip clip;
        std::string clipPath;
        const int selected = editor.m_Scene.m_Selected;
        if (animation_editor::CreateClipAsset(
                editor, animation_editor::UniquePath(folder, m_aNewClipName, animation_editor::CLIP_EXTENSION), clip,
                clipPath))
        {
            if (m_CreateForEntity && selected >= 0 && selected < static_cast<int>(editor.m_Scene.m_vEntities.size()))
            {
                CEntity& entity = editor.m_Scene.m_vEntities[static_cast<size_t>(selected)];
                quark::SAnimatorController controller;
                quark::animator::AddState(controller.m_vLayers.front(), std::filesystem::path(clipPath).stem().string(),
                                          clipPath, 300.0f, 120.0f);
                std::string controllerPath;
                if (animation_editor::CreateControllerAsset(
                        editor,
                        animation_editor::UniquePath(folder, entity.m_Name, animation_editor::CONTROLLER_EXTENSION),
                        controller, controllerPath) &&
                    entity.GetComponents())
                {
                    editor.SaveState();
                    auto pAnimator = std::make_shared<CAnimatorComponent>();
                    pAnimator->m_ControllerPath = controllerPath;
                    entity.GetComponents()->AddComponent(pAnimator);
                    editor.m_SceneDirty = true;
                    m_EntityId = entity.m_Id;
                    m_Source = SAnimatorSource{ controllerPath, -1 };
                    m_Motion = clipPath;
                }
            }
            else if (const quark::SAnimatorController* pController = animation_editor::GetController(editor, m_Source))
            {
                quark::SAnimatorController controller = *pController;
                quark::SAnimatorLayer& layer = controller.m_vLayers.front();
                const float y = 120.0f + 60.0f * static_cast<float>(layer.m_vStates.size());
                quark::animator::AddState(layer, std::filesystem::path(clipPath).stem().string(), clipPath, 300.0f, y);
                editor.m_Ui.m_AnimationUndo.EditController(editor, m_Source, controller);
                m_Motion = clipPath;
            }
            m_vSelection.clear();
            m_Time = 0.0f;
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(lang.Word("cancel")))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void CAnimationWindow::DrawToolbar(CEditor& editor, quark::SAnimationClip& clip)
{
    CAnimatorPreview& preview = editor.m_Ui.m_AnimatorPreview;
    const bool canPreview = m_EntityId >= 0 && !editor.m_IsPlaying;
    const bool wasPreviewing = m_Previewing;
    ImGui::BeginDisabled(!canPreview);
    if (wasPreviewing)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    }
    if (ImGui::Button(lang.Word("preview")))
    {
        m_Previewing = !m_Previewing;
        if (!m_Previewing)
        {
            preview.Stop(editor);
        }
    }
    if (wasPreviewing)
    {
        ImGui::PopStyleColor();
    }
    ImGui::SameLine();
    if (ToolButton("##Record", EToolIcon::RECORD, preview.IsRecording()))
    {
        m_Previewing = true;
        SyncPreview(editor);
        preview.SetRecording(!preview.IsRecording());
    }
    ImGui::SetItemTooltip("%s", lang.Word("animation_record"));
    ImGui::SameLine();
    if (ToolButton("##First", EToolIcon::FIRST, false))
    {
        SetTime(editor, 0.0f);
    }
    ImGui::SameLine();
    if (ToolButton("##Previous", EToolIcon::PREVIOUS, false))
    {
        SetTime(editor, NextKeyTime(clip, m_Time, false));
    }
    ImGui::SameLine();
    const bool playing = preview.IsActive() && preview.IsPlaying();
    if (ToolButton("##Play", playing ? EToolIcon::PAUSE : EToolIcon::PLAY, playing))
    {
        m_Previewing = true;
        SyncPreview(editor);
        preview.SetPlaying(!playing);
    }
    ImGui::SameLine();
    if (ToolButton("##Next", EToolIcon::NEXT, false))
    {
        SetTime(editor, NextKeyTime(clip, m_Time, true));
    }
    ImGui::SameLine();
    if (ToolButton("##Last", EToolIcon::LAST, false))
    {
        SetTime(editor, quark::animation_clip::GetLength(clip));
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    int frame = quark::animation_clip::TimeToFrame(clip, m_Time);
    ImGui::SetNextItemWidth(60.0f);
    if (ImGui::InputInt("##Frame", &frame, 0, 0))
    {
        SetTime(editor, quark::animation_clip::FrameToTime(clip, std::max(0, frame)));
    }
    ImGui::SetItemTooltip("%s", lang.Word("animation_frame"));
    ImGui::SameLine();
    DrawClipCombo(editor);
    ImGui::SameLine();
    ImGui::TextUnformatted(lang.Word("animation_samples"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(55.0f);
    ImGui::DragFloat("##Samples", &clip.m_SampleRate, 0.2f, quark::animation_clip::MIN_SAMPLE_RATE,
                     quark::animation_clip::MAX_SAMPLE_RATE, "%g");
    ImGui::SameLine();
    if (ImGui::Button(lang.Word("animation_add_keyframe")))
    {
        AddKeyframe(editor, clip, m_Time);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(clip.m_vEvents.size() >= static_cast<size_t>(quark::animation_clip::MAX_EVENTS));
    if (ImGui::Button(lang.Word("animation_add_event")))
    {
        quark::SAnimationEvent event;
        event.m_Time = quark::animation_clip::SnapTime(clip, m_Time);
        clip.m_vEvents.push_back(event);
        m_SelectedEvent = static_cast<int>(clip.m_vEvents.size()) - 1;
        ImGui::OpenPopup("##EventPopup");
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("...##ClipSettings"))
    {
        ImGui::OpenPopup("##ClipSettings");
    }
    ImGui::SetItemTooltip("%s", lang.Word("animator_settings"));
    if (ImGui::BeginPopup("##ClipSettings"))
    {
        ImGui::Checkbox(lang.Word("animation_loop_time"), &clip.m_LoopTime);
        ImGui::BeginDisabled(!clip.m_LoopTime);
        ImGui::SetNextItemWidth(120.0f);
        ImGui::DragFloat(lang.Word("animator_cycle_offset"), &clip.m_CycleOffset, 0.01f, 0.0f, 1.0f, "%.2f");
        ImGui::EndDisabled();
        if (animation_editor::IsEmbeddedMotion(m_Motion))
        {
            ImGui::SetNextItemWidth(160.0f);
            InputString(lang.Word("name"), clip.m_Name);
        }
        ImGui::EndPopup();
    }
}

void CAnimationWindow::DrawClipCombo(CEditor& editor)
{
    const quark::SAnimatorController* pController = animation_editor::GetController(editor, m_Source);
    std::string preview = m_Motion;
    if (pController)
    {
        animation_editor::CollectMotions(*pController, m_vMotions);
        preview = animation_editor::GetMotionName(*pController, m_Motion);
    }
    else
    {
        m_vMotions = { m_Motion };
        preview = std::filesystem::path(m_Motion).stem().string();
    }
    ImGui::SetNextItemWidth(170.0f);
    if (!ImGui::BeginCombo("##Clip", preview.c_str(), ImGuiComboFlags_HeightLarge))
    {
        return;
    }
    for (const std::string& motion : m_vMotions)
    {
        const std::string label = (pController ? animation_editor::GetMotionName(*pController, motion)
                                               : std::filesystem::path(motion).stem().string()) +
            "##" + motion;
        if (ImGui::Selectable(label.c_str(), motion == m_Motion) && motion != m_Motion)
        {
            m_Motion = motion;
            m_vSelection.clear();
            m_SelectedEvent = -1;
            m_Time = 0.0f;
        }
    }
    if (pController)
    {
        ImGui::Separator();
        if (ImGui::Selectable(lang.Word("animation_create_new_clip")))
        {
            m_CreateForEntity = false;
            std::snprintf(m_aNewClipName, sizeof(m_aNewClipName), "%s", "New Animation");
            m_OpenCreatePopup = true;
        }
    }
    ImGui::EndCombo();
}

void CAnimationWindow::DrawHeader(CEditor& editor, quark::SAnimationClip& clip, float left, float width)
{
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 rulerMin(left, origin.y);
    const ImVec2 rulerMax(left + width, origin.y + RULER_HEIGHT);
    ImGui::SetCursorScreenPos(rulerMin);
    ImGui::InvisibleButton("##Ruler", ImVec2(std::max(width, 1.0f), RULER_HEIGHT),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
    const bool rulerHovered = ImGui::IsItemHovered();
    if (rulerHovered)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    NavigateTimeline(rulerHovered, ImGui::IsItemActive());
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
    {
        BeginScrub(editor, clip, false);
    }
    pDraw->AddRectFilled(rulerMin, rulerMax, IM_COL32(36, 36, 36, 255));
    const float frameWidth = m_PixelsPerSecond / std::max(clip.m_SampleRate, 1.0f);
    int frameStep = 1;
    while (frameWidth * static_cast<float>(frameStep) < 6.0f)
    {
        frameStep *= 2;
    }
    int labelStep = frameStep;
    while (frameWidth * static_cast<float>(labelStep) < 60.0f)
    {
        labelStep *= 2;
    }
    const int firstFrame = std::max(0, static_cast<int>(std::floor(m_ViewStart * clip.m_SampleRate)));
    const int lastFrame = static_cast<int>(std::ceil(XToTime(left + width) * clip.m_SampleRate));
    for (int frame = firstFrame - firstFrame % frameStep; frame <= lastFrame; frame += frameStep)
    {
        const float x = TimeToX(static_cast<float>(frame) / clip.m_SampleRate);
        if (x < left || x > left + width)
        {
            continue;
        }
        const bool labeled = frame % labelStep == 0;
        pDraw->AddLine(ImVec2(x, rulerMax.y - (labeled ? 10.0f : 4.0f)), ImVec2(x, rulerMax.y), COLOR_TICK);
        if (labeled)
        {
            const std::string text = FormatTime(static_cast<float>(frame) / clip.m_SampleRate, clip.m_SampleRate);
            pDraw->AddText(ImVec2(x + 3.0f, rulerMin.y + 1.0f), IM_COL32(170, 170, 170, 255), text.c_str());
        }
    }
    const ImVec2 eventsMin(left, rulerMax.y);
    const ImVec2 eventsMax(left + width, rulerMax.y + EVENT_HEIGHT);
    ImGui::SetCursorScreenPos(eventsMin);
    ImGui::InvisibleButton("##Events", ImVec2(std::max(width, 1.0f), EVENT_HEIGHT),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    const bool eventsHovered = ImGui::IsItemHovered();
    NavigateTimeline(eventsHovered, ImGui::IsItemActive());
    pDraw->AddRectFilled(eventsMin, eventsMax, IM_COL32(40, 40, 40, 255));
    pDraw->AddLine(ImVec2(eventsMin.x, eventsMax.y - 1.0f), ImVec2(eventsMax.x, eventsMax.y - 1.0f), COLOR_TICK);
    DrawPlayhead(editor, rulerMin.y, eventsMax.y, left + width);
    int hoveredEvent = -1;
    for (int i = 0; i < static_cast<int>(clip.m_vEvents.size()); ++i)
    {
        float time = clip.m_vEvents[static_cast<size_t>(i)].m_Time;
        if (m_DraggingEvent && i == m_SelectedEvent)
        {
            time = std::max(0.0f, time + m_DragDelta);
        }
        const float x = TimeToX(time);
        if (x < left - 6.0f || x > left + width + 6.0f)
        {
            continue;
        }
        const ImVec2 top(x, eventsMin.y + 2.0f);
        const ImU32 color = i == m_SelectedEvent ? COLOR_KEY_SELECTED : COLOR_KEY;
        pDraw->AddRectFilled(ImVec2(x - 3.0f, top.y), ImVec2(x + 3.0f, eventsMax.y - 6.0f), color);
        pDraw->AddTriangleFilled(ImVec2(x - 3.0f, eventsMax.y - 6.0f), ImVec2(x + 3.0f, eventsMax.y - 6.0f),
                                 ImVec2(x, eventsMax.y - 2.0f), color);
        if (eventsHovered && std::fabs(ImGui::GetIO().MousePos.x - x) <= 5.0f)
        {
            hoveredEvent = i;
            const quark::SAnimationEvent& event = clip.m_vEvents[static_cast<size_t>(i)];
            ImGui::SetTooltip("%s",
                              event.m_Function.empty() ? lang.Word("animation_no_function") : event.m_Function.c_str());
        }
    }
    const bool overPlayhead = eventsHovered && hoveredEvent < 0 && IsOverPlayhead(ImGui::GetIO().MousePos.x);
    if (overPlayhead)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    if (hoveredEvent >= 0 &&
        (ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right)))
    {
        m_vSelection.clear();
    }
    if (overPlayhead && ImGui::IsItemClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        BeginScrub(editor, clip, true);
    }
    else if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
    {
        m_SelectedEvent = hoveredEvent;
        m_DraggingEvent = hoveredEvent >= 0;
        m_DragStartX = ImGui::GetIO().MousePos.x;
        m_DragDelta = 0.0f;
        if (hoveredEvent >= 0 && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            m_DraggingEvent = false;
            ImGui::OpenPopup("##EventPopup");
        }
        else if (hoveredEvent < 0 && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
                 clip.m_vEvents.size() < static_cast<size_t>(quark::animation_clip::MAX_EVENTS))
        {
            quark::SAnimationEvent event;
            event.m_Time = quark::animation_clip::SnapTime(clip, std::max(0.0f, XToTime(ImGui::GetIO().MousePos.x)));
            clip.m_vEvents.push_back(event);
            m_SelectedEvent = static_cast<int>(clip.m_vEvents.size()) - 1;
            ImGui::OpenPopup("##EventPopup");
        }
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
    {
        m_SelectedEvent = hoveredEvent;
        m_MenuTime = quark::animation_clip::SnapTime(clip, std::max(0.0f, XToTime(ImGui::GetIO().MousePos.x)));
        ImGui::OpenPopup("##EventMenu");
    }
    if (m_DraggingEvent)
    {
        const float deltaTime = (ImGui::GetIO().MousePos.x - m_DragStartX) / m_PixelsPerSecond;
        m_DragDelta = std::round(deltaTime * clip.m_SampleRate) / clip.m_SampleRate;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            if (m_SelectedEvent >= 0 && m_SelectedEvent < static_cast<int>(clip.m_vEvents.size()))
            {
                quark::SAnimationEvent& event = clip.m_vEvents[static_cast<size_t>(m_SelectedEvent)];
                event.m_Time = std::max(0.0f, event.m_Time + m_DragDelta);
            }
            m_DraggingEvent = false;
            m_DragDelta = 0.0f;
        }
    }
    if (ImGui::BeginPopup("##EventMenu"))
    {
        if (ImGui::MenuItem(lang.Word("animation_add_event"), nullptr, false,
                            clip.m_vEvents.size() < static_cast<size_t>(quark::animation_clip::MAX_EVENTS)))
        {
            quark::SAnimationEvent event;
            event.m_Time = m_MenuTime;
            clip.m_vEvents.push_back(event);
            m_SelectedEvent = static_cast<int>(clip.m_vEvents.size()) - 1;
        }
        if (ImGui::MenuItem(lang.Word("copy"), "Ctrl+C", false, m_SelectedEvent >= 0))
        {
            m_Clipboard.CopyEvent(clip, m_SelectedEvent);
        }
        if (ImGui::MenuItem(lang.Word("paste"), "Ctrl+V", false, !m_Clipboard.IsEmpty()))
        {
            Paste(clip, m_MenuTime);
        }
        if (ImGui::MenuItem(lang.Word("delete"), nullptr, false,
                            m_SelectedEvent >= 0 && m_SelectedEvent < static_cast<int>(clip.m_vEvents.size())))
        {
            clip.m_vEvents.erase(clip.m_vEvents.begin() + m_SelectedEvent);
            m_SelectedEvent = -1;
        }
        ImGui::EndPopup();
    }
    DrawEventPopup(clip);
    DrawTimeOverlay(clip, rulerMin.y, eventsMax.y, left + width);
    DrawPlayheadHandle(editor, rulerMin.y, left + width);
    ImGui::SetCursorScreenPos(ImVec2(origin.x, eventsMax.y));
}

void CAnimationWindow::DrawBody(CEditor& editor, quark::SAnimationClip& clip)
{
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float totalWidth = ImGui::GetContentRegionAvail().x;
    const float timelineWidth = std::max(50.0f, totalWidth - PROPERTY_WIDTH);
    m_TimelineLeft = origin.x + PROPERTY_WIDTH;
    UpdateScrub(editor, clip, timelineWidth);
    DrawHeader(editor, clip, m_TimelineLeft, timelineWidth);
    const float footerHeight = ImGui::GetFrameHeightWithSpacing();
    const float bodyHeight = std::max(ROW_HEIGHT * 2.0f, ImGui::GetContentRegionAvail().y - footerHeight);
    ImGui::BeginChild("##AnimationBody", ImVec2(0.0f, bodyHeight), ImGuiChildFlags_None);
    const ImVec2 bodyOrigin = ImGui::GetCursorScreenPos();
    std::vector<int> vRows = { SUMMARY_ROW };
    if (!clip.m_vSpriteKeys.empty())
    {
        vRows.push_back(SPRITE_ROW);
    }
    for (int i = 0; i < static_cast<int>(clip.m_vCurves.size()); ++i)
    {
        vRows.push_back(i);
    }
    m_vRows.clear();
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < vRows.size(); ++i)
    {
        const float top = bodyOrigin.y + static_cast<float>(i) * ROW_HEIGHT;
        m_vRows.push_back({ vRows[i], top, top + ROW_HEIGHT });
        if (i % 2 == 1)
        {
            pDraw->AddRectFilled(ImVec2(bodyOrigin.x, top), ImVec2(bodyOrigin.x + PROPERTY_WIDTH, top + ROW_HEIGHT),
                                 COLOR_ROW_ALT);
        }
        ImGui::PushID(vRows[i] + 10);
        DrawPropertyRow(editor, clip, vRows[i], ImVec2(bodyOrigin.x, top), PROPERTY_WIDTH - 8.0f);
        ImGui::PopID();
    }
    const float rowsHeight = static_cast<float>(vRows.size()) * ROW_HEIGHT;
    ImGui::SetCursorScreenPos(ImVec2(bodyOrigin.x + 4.0f, bodyOrigin.y + rowsHeight + 4.0f));
    if (ImGui::Button(lang.Word("animation_add_property"), ImVec2(PROPERTY_WIDTH - 16.0f, 0.0f)))
    {
        ImGui::OpenPopup("##AddProperty");
    }
    DrawAddPropertyMenu(editor, clip);
    const float areaHeight =
        std::max(rowsHeight + ImGui::GetFrameHeightWithSpacing() + 8.0f, ImGui::GetWindowHeight() - 4.0f);
    const ImVec2 areaPos(bodyOrigin.x + PROPERTY_WIDTH, bodyOrigin.y);
    const ImVec2 areaSize(timelineWidth, areaHeight);
    if (m_View == EAnimationView::DOPESHEET)
    {
        DrawDopesheet(editor, clip, areaPos, areaSize);
    }
    else
    {
        DrawCurves(editor, clip, areaPos, areaSize);
    }
    DrawTimeOverlay(clip, areaPos.y, areaPos.y + areaSize.y, areaPos.x + areaSize.x);
    DrawKeyMenu(editor, clip);
    DrawSpritePopup(editor, clip);
    ImGui::SetCursorScreenPos(ImVec2(bodyOrigin.x, bodyOrigin.y + areaHeight));
    ImGui::Dummy(ImVec2(1.0f, 1.0f));
    ImGui::EndChild();

    if (ImGui::RadioButton(lang.Word("animation_dopesheet"), m_View == EAnimationView::DOPESHEET))
    {
        m_View = EAnimationView::DOPESHEET;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton(lang.Word("animation_curves"), m_View == EAnimationView::CURVES))
    {
        m_View = EAnimationView::CURVES;
    }

    if (m_Focused && !ImGui::GetIO().WantTextInput)
    {
        HandleShortcuts(editor, clip);
    }
}

void CAnimationWindow::DrawPropertyRow(CEditor& editor, quark::SAnimationClip& clip, int row, const ImVec2& position,
                                       float width)
{
    if (row == SUMMARY_ROW)
    {
        ImGui::SetCursorScreenPos(ImVec2(position.x + 6.0f, position.y + 3.0f));
        const std::string name = animation_editor::IsEmbeddedMotion(m_Motion)
            ? clip.m_Name
            : std::filesystem::path(m_Motion).stem().string();
        if (!quark::skeletal_animation::IsSkeletonClip(clip))
        {
            ImGui::TextDisabled("%s", name.c_str());
            return;
        }
        ImGui::TextDisabled("%s  (%s)", name.c_str(),
                            std::filesystem::path(clip.m_ModelPath).filename().string().c_str());
        ImGui::SetItemTooltip("%s: %s", clip.m_ModelPath.c_str(), clip.m_ModelAnimation.c_str());
        return;
    }
    const float valueWidth = 70.0f;
    const std::string label = row == SPRITE_ROW ? SpriteLabel(clip.m_SpritePath)
                                                : PropertyLabel(clip.m_vCurves[static_cast<size_t>(row)].m_Path,
                                                                clip.m_vCurves[static_cast<size_t>(row)].m_Property);
    const bool visible = std::find(m_vVisibleCurves.begin(), m_vVisibleCurves.end(), row) != m_vVisibleCurves.end();
    ImGui::SetCursorScreenPos(ImVec2(position.x + 4.0f, position.y + 1.0f));
    if (ImGui::Selectable(label.c_str(), visible, ImGuiSelectableFlags_AllowOverlap,
                          ImVec2(width - valueWidth - 8.0f, ROW_HEIGHT - 2.0f)))
    {
        if (!ImGui::GetIO().KeyCtrl)
        {
            m_vVisibleCurves.clear();
        }
        if (visible && ImGui::GetIO().KeyCtrl)
        {
            std::erase(m_vVisibleCurves, row);
        }
        else
        {
            m_vVisibleCurves.push_back(row);
        }
    }
    ImGui::SetItemTooltip("%s", label.c_str());
    bool remove = false;
    if (ImGui::BeginPopupContextItem("##PropertyMenu"))
    {
        if (ImGui::MenuItem(lang.Word("animation_remove_property")))
        {
            remove = true;
        }
        if (row == SPRITE_ROW && ImGui::MenuItem(lang.Word("animation_fill_from_sheet")))
        {
            const std::string sheet =
                GetSpriteSheet(editor, clip, clip.m_vSpriteKeys.empty() ? nullptr : &clip.m_vSpriteKeys.front());
            const int count =
                std::min(quark::CSpriteSystem::Get().GetSpriteCount(sheet), quark::animation_clip::MAX_SPRITE_KEYS);
            if (count > 0)
            {
                clip.m_vSpriteKeys.clear();
                for (int i = 0; i < count; ++i)
                {
                    clip.m_vSpriteKeys.push_back({ quark::animation_clip::FrameToTime(clip, i), sheet, i });
                }
            }
        }
        ImGui::EndPopup();
    }
    ImGui::SetCursorScreenPos(ImVec2(position.x + width - valueWidth, position.y + 1.0f));
    ImGui::SetNextItemWidth(valueWidth);
    const float time = quark::animation_clip::SnapTime(clip, m_Time);
    if (row == SPRITE_ROW)
    {
        const quark::SSpriteKey* pKey = quark::animation_clip::EvaluateSprite(clip, m_Time);
        int index = pKey ? pKey->m_Index : 0;
        if (ImGui::DragInt("##SpriteIndex", &index, 0.1f, 0, 100000))
        {
            InsertSpriteKey(clip, { time, pKey ? pKey->m_Sprite : GetSpriteSheet(editor, clip, nullptr), index });
        }
    }
    else
    {
        quark::SAnimationCurve& curve = clip.m_vCurves[static_cast<size_t>(row)];
        float value = quark::animation_clip::Evaluate(curve, m_Time);
        bool changed = false;
        if (curve.m_Property == quark::EAnimationProperty::SPRITE_FLIP_X ||
            curve.m_Property == quark::EAnimationProperty::SPRITE_FLIP_Y ||
            curve.m_Property == quark::EAnimationProperty::SPRITE_ENABLED ||
            curve.m_Property == quark::EAnimationProperty::LIGHT_2D_ENABLED)
        {
            bool enabled = value >= 0.5f;
            changed = ImGui::Checkbox("##Value", &enabled);
            value = enabled ? 1.0f : 0.0f;
        }
        else if (curve.m_Property == quark::EAnimationProperty::SPRITE_ORDER_IN_LAYER)
        {
            int integer = static_cast<int>(std::lround(value));
            changed = ImGui::DragInt("##Value", &integer);
            value = static_cast<float>(integer);
        }
        else
        {
            changed = ImGui::DragFloat("##Value", &value, 0.01f, 0.0f, 0.0f, "%.3f");
        }
        if (changed)
        {
            quark::SAnimationKey key;
            key.m_Time = time;
            key.m_Value = value;
            InsertKey(curve, key);
            quark::animation_clip::RecalculateTangents(curve);
        }
    }
    if (remove)
    {
        if (row == SPRITE_ROW)
        {
            clip.m_vSpriteKeys.clear();
            clip.m_SpritePath.clear();
        }
        else
        {
            clip.m_vCurves.erase(clip.m_vCurves.begin() + row);
        }
        m_vSelection.clear();
        m_vVisibleCurves.clear();
    }
}

void CAnimationWindow::DrawDopesheet(CEditor& editor, quark::SAnimationClip& clip, const ImVec2& position,
                                     const ImVec2& size)
{
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetCursorScreenPos(position);
    ImGui::InvisibleButton("##Dopesheet", size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    const ImVec2 max(position.x + size.x, position.y + size.y);
    pDraw->PushClipRect(position, max, true);
    pDraw->AddRectFilled(position, max, COLOR_TIMELINE);
    for (size_t i = 0; i < m_vRows.size(); ++i)
    {
        if (i % 2 == 1)
        {
            pDraw->AddRectFilled(ImVec2(position.x, m_vRows[i].m_Top), ImVec2(max.x, m_vRows[i].m_Bottom),
                                 COLOR_ROW_ALT);
        }
    }
    const float frameWidth = m_PixelsPerSecond / std::max(clip.m_SampleRate, 1.0f);
    if (frameWidth >= 6.0f)
    {
        const int firstFrame = std::max(0, static_cast<int>(std::floor(m_ViewStart * clip.m_SampleRate)));
        const int lastFrame = static_cast<int>(std::ceil(XToTime(max.x) * clip.m_SampleRate));
        for (int frame = firstFrame; frame <= lastFrame; ++frame)
        {
            const float x = TimeToX(static_cast<float>(frame) / clip.m_SampleRate);
            pDraw->AddLine(ImVec2(x, position.y), ImVec2(x, max.y), IM_COL32(52, 52, 52, 255));
        }
    }
    DrawPlayhead(editor, position.y, max.y, max.x);
    struct SHit
    {
        int m_Row = 0;
        float m_Time = 0.0f;
        bool m_Valid = false;
    };
    SHit hit;
    std::vector<float> vTimes;
    for (const SRowLayout& row : m_vRows)
    {
        const float centerY = (row.m_Top + row.m_Bottom) * 0.5f;
        GetRowTimes(clip, row.m_Row, vTimes);
        for (size_t k = 0; k < vTimes.size(); ++k)
        {
            const float time = vTimes[k];
            const bool selected = row.m_Row == SUMMARY_ROW
                ? std::any_of(m_vSelection.begin(), m_vSelection.end(),
                              [time](const SAnimationKeySelection& selection)
                              {
                                  return std::fabs(selection.m_Time - time) < TIME_EPSILON;
                              })
                : IsSelected(row.m_Row, time);
            const float drawTime = selected && m_Dragging ? std::max(0.0f, time + m_DragDelta) : time;
            const float x = TimeToX(drawTime);
            if (x < position.x - KEY_SIZE * 4.0f || x > max.x + KEY_SIZE * 4.0f)
            {
                continue;
            }
            if (row.m_Row == SPRITE_ROW)
            {
                const quark::SSpriteKey& key = clip.m_vSpriteKeys[k];
                const float thumb = ROW_HEIGHT - 4.0f;
                DrawSprite(pDraw, GetSpriteSheet(editor, clip, &key), key.m_Index, ImVec2(x + 2.0f, row.m_Top + 2.0f),
                           ImVec2(x + 2.0f + thumb, row.m_Top + 2.0f + thumb));
            }
            DrawDiamond(pDraw, ImVec2(x, centerY), KEY_SIZE, selected ? COLOR_KEY_SELECTED : COLOR_KEY);
            if (hovered && !hit.m_Valid && std::fabs(io.MousePos.x - x) <= KEY_SIZE + 1.0f &&
                io.MousePos.y >= row.m_Top && io.MousePos.y < row.m_Bottom)
            {
                hit = { row.m_Row, time, true };
            }
        }
    }
    int hoveredRow = SUMMARY_ROW;
    for (const SRowLayout& row : m_vRows)
    {
        if (io.MousePos.y >= row.m_Top && io.MousePos.y < row.m_Bottom)
        {
            hoveredRow = row.m_Row;
        }
    }
    if (m_BoxSelecting)
    {
        const ImVec2 boxMin(std::min(m_BoxStart.x, io.MousePos.x), std::min(m_BoxStart.y, io.MousePos.y));
        const ImVec2 boxMax(std::max(m_BoxStart.x, io.MousePos.x), std::max(m_BoxStart.y, io.MousePos.y));
        pDraw->AddRectFilled(boxMin, boxMax, IM_COL32(90, 165, 255, 40));
        pDraw->AddRect(boxMin, boxMax, IM_COL32(90, 165, 255, 160));
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            if (!io.KeyShift)
            {
                m_vSelection.clear();
            }
            for (const SRowLayout& row : m_vRows)
            {
                const float centerY = (row.m_Top + row.m_Bottom) * 0.5f;
                if (centerY < boxMin.y || centerY > boxMax.y)
                {
                    continue;
                }
                GetRowTimes(clip, row.m_Row, vTimes);
                for (const float time : vTimes)
                {
                    const float x = TimeToX(time);
                    if (x < boxMin.x || x > boxMax.x)
                    {
                        continue;
                    }
                    if (row.m_Row == SUMMARY_ROW)
                    {
                        SelectAtTime(clip, time, true);
                    }
                    else if (!IsSelected(row.m_Row, time))
                    {
                        m_vSelection.push_back({ row.m_Row, time });
                    }
                }
            }
            m_BoxSelecting = false;
        }
    }
    pDraw->PopClipRect();

    NavigateTimeline(hovered, active);
    const bool overPlayhead =
        hovered && !hit.m_Valid && !m_BoxSelecting && !m_Dragging && IsOverPlayhead(io.MousePos.x);
    if (overPlayhead)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
    {
        m_SelectedEvent = -1;
        if (hit.m_Valid)
        {
            const bool alreadySelected = hit.m_Row == SUMMARY_ROW
                ? std::any_of(m_vSelection.begin(), m_vSelection.end(),
                              [&hit](const SAnimationKeySelection& selection)
                              {
                                  return std::fabs(selection.m_Time - hit.m_Time) < TIME_EPSILON;
                              })
                : IsSelected(hit.m_Row, hit.m_Time);
            if (!alreadySelected || io.KeyShift)
            {
                if (hit.m_Row == SUMMARY_ROW)
                {
                    SelectAtTime(clip, hit.m_Time, io.KeyShift);
                }
                else
                {
                    if (!io.KeyShift)
                    {
                        m_vSelection.clear();
                    }
                    m_vSelection.push_back({ hit.m_Row, hit.m_Time });
                }
            }
            m_Dragging = true;
            m_DragStartX = io.MousePos.x;
            m_DragDelta = 0.0f;
            if (hit.m_Row == SPRITE_ROW && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                m_Dragging = false;
                const auto it = std::find_if(clip.m_vSpriteKeys.begin(), clip.m_vSpriteKeys.end(),
                                             [&hit](const quark::SSpriteKey& key)
                                             {
                                                 return std::fabs(key.m_Time - hit.m_Time) < TIME_EPSILON;
                                             });
                m_SpriteKey = it != clip.m_vSpriteKeys.end() ? static_cast<int>(it - clip.m_vSpriteKeys.begin()) : -1;
                ImGui::OpenPopup("##SpritePicker");
            }
            SetTime(editor, hit.m_Time);
        }
        else if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && hoveredRow != SUMMARY_ROW)
        {
            AddKey(editor, clip, hoveredRow,
                   quark::animation_clip::SnapTime(clip, std::max(0.0f, XToTime(io.MousePos.x))));
        }
        else if (overPlayhead)
        {
            BeginScrub(editor, clip, true);
        }
        else
        {
            m_BoxSelecting = true;
            m_BoxStart = io.MousePos;
        }
    }
    if (m_Dragging)
    {
        const float deltaTime = (io.MousePos.x - m_DragStartX) / m_PixelsPerSecond;
        m_DragDelta = std::round(deltaTime * clip.m_SampleRate) / clip.m_SampleRate;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            if (m_DragDelta != 0.0f)
            {
                MoveSelection(clip, m_DragDelta);
            }
            m_Dragging = false;
            m_DragDelta = 0.0f;
        }
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
    {
        m_MenuRow = hit.m_Valid ? hit.m_Row : hoveredRow;
        m_MenuTime =
            hit.m_Valid ? hit.m_Time : quark::animation_clip::SnapTime(clip, std::max(0.0f, XToTime(io.MousePos.x)));
        if (hit.m_Valid && !IsSelected(hit.m_Row, hit.m_Time) && hit.m_Row != SUMMARY_ROW)
        {
            m_vSelection = { { hit.m_Row, hit.m_Time } };
        }
        else if (hit.m_Valid && hit.m_Row == SUMMARY_ROW)
        {
            SelectAtTime(clip, hit.m_Time, false);
        }
        ImGui::OpenPopup("##KeyMenu");
    }
}

void CAnimationWindow::DrawCurves(CEditor& editor, quark::SAnimationClip& clip, const ImVec2& position,
                                  const ImVec2& size)
{
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetCursorScreenPos(position);
    ImGui::InvisibleButton("##Curves", size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    const ImVec2 max(position.x + size.x, position.y + size.y);
    std::vector<int> vCurves;
    for (int i = 0; i < static_cast<int>(clip.m_vCurves.size()); ++i)
    {
        if (m_vVisibleCurves.empty() ||
            std::find(m_vVisibleCurves.begin(), m_vVisibleCurves.end(), i) != m_vVisibleCurves.end())
        {
            vCurves.push_back(i);
        }
    }
    if (!m_Dragging)
    {
        float minValue = FLT_MAX;
        float maxValue = -FLT_MAX;
        const float end = ClipEnd(clip);
        for (const int index : vCurves)
        {
            const quark::SAnimationCurve& curve = clip.m_vCurves[static_cast<size_t>(index)];
            for (int sample = 0; sample <= 64; ++sample)
            {
                const float value = quark::animation_clip::Evaluate(curve, end * static_cast<float>(sample) / 64.0f);
                minValue = std::min(minValue, value);
                maxValue = std::max(maxValue, value);
            }
        }
        if (minValue > maxValue)
        {
            minValue = 0.0f;
            maxValue = 1.0f;
        }
        const float padding = std::max((maxValue - minValue) * 0.1f, 0.5f);
        m_CurveMin = minValue - padding;
        m_CurveMax = maxValue + padding;
    }
    const float top = position.y + 8.0f;
    const float bottom = max.y - 8.0f;
    const auto valueToY = [&](float value)
    {
        return bottom - (value - m_CurveMin) / std::max(m_CurveMax - m_CurveMin, 0.0001f) * (bottom - top);
    };
    const auto yToValue = [&](float y)
    {
        return m_CurveMin + (bottom - y) / std::max(bottom - top, 1.0f) * (m_CurveMax - m_CurveMin);
    };
    pDraw->PushClipRect(position, max, true);
    pDraw->AddRectFilled(position, max, COLOR_TIMELINE);
    const float range = m_CurveMax - m_CurveMin;
    const float rawStep = std::max(range * ImGui::GetFontSize() * 2.0f / std::max(bottom - top, 1.0f), 0.0001f);
    const float magnitude = std::pow(10.0f, std::floor(std::log10(rawStep)));
    const float normalized = rawStep / magnitude;
    const float step = magnitude *
        (normalized <= 1.0f       ? 1.0f
             : normalized <= 2.0f ? 2.0f
             : normalized <= 5.0f ? 5.0f
                                  : 10.0f);
    for (float value = std::ceil(m_CurveMin / step) * step; value <= m_CurveMax; value += step)
    {
        const float y = valueToY(value);
        pDraw->AddLine(ImVec2(position.x, y), ImVec2(max.x, y), IM_COL32(54, 54, 54, 255));
        char aLabel[32] = {};
        std::snprintf(aLabel, sizeof(aLabel), "%g", std::fabs(value) < step * 0.01f ? 0.0f : value);
        pDraw->AddText(ImVec2(position.x + 3.0f, y - ImGui::GetFontSize()), IM_COL32(130, 130, 130, 255), aLabel);
    }
    DrawPlayhead(editor, position.y, max.y, max.x);
    struct SCurveHit
    {
        int m_Curve = -1;
        float m_Time = 0.0f;
        int m_Handle = 0;
    };
    SCurveHit hit;
    for (const int index : vCurves)
    {
        const quark::SAnimationCurve& curve = clip.m_vCurves[static_cast<size_t>(index)];
        const ImU32 color = CurveColor(curve.m_Property);
        ImVec2 previous;
        for (float x = std::max(position.x, TimeToX(0.0f)); x <= max.x; x += 2.0f)
        {
            const ImVec2 point(x, valueToY(quark::animation_clip::Evaluate(curve, XToTime(x))));
            if (x > std::max(position.x, TimeToX(0.0f)))
            {
                pDraw->AddLine(previous, point, color, 1.5f);
            }
            previous = point;
        }
        for (const quark::SAnimationKey& key : curve.m_vKeys)
        {
            const bool selected = IsSelected(index, key.m_Time);
            const float time = selected && m_Dragging ? std::max(0.0f, key.m_Time + m_DragDelta) : key.m_Time;
            const float value = selected && m_Dragging ? key.m_Value + m_DragValueDelta : key.m_Value;
            const ImVec2 point(TimeToX(time), valueToY(value));
            pDraw->AddRectFilled(ImVec2(point.x - 3.5f, point.y - 3.5f), ImVec2(point.x + 3.5f, point.y + 3.5f),
                                 selected ? COLOR_KEY_SELECTED : COLOR_KEY);
            if (hovered && hit.m_Curve < 0 && std::fabs(io.MousePos.x - point.x) <= 5.0f &&
                std::fabs(io.MousePos.y - point.y) <= 5.0f)
            {
                hit = { index, key.m_Time, 0 };
            }
            if (selected && key.m_Mode == quark::EAnimationTangentMode::FREE && m_vSelection.size() == 1)
            {
                const float pixelsPerValue = (bottom - top) / std::max(m_CurveMax - m_CurveMin, 0.0001f);
                for (const int side : { -1, 1 })
                {
                    const float tangent = side < 0 ? key.m_InTangent : key.m_OutTangent;
                    ImVec2 direction(m_PixelsPerSecond, -tangent * pixelsPerValue);
                    const float length = std::sqrt(direction.x * direction.x + direction.y * direction.y);
                    direction = ImVec2(direction.x / length * 40.0f * static_cast<float>(side),
                                       direction.y / length * 40.0f * static_cast<float>(side));
                    const ImVec2 handle(point.x + direction.x, point.y + direction.y);
                    pDraw->AddLine(point, handle, IM_COL32(200, 200, 200, 180));
                    pDraw->AddCircleFilled(handle, 3.5f, IM_COL32(230, 230, 230, 255));
                    if (hovered && std::fabs(io.MousePos.x - handle.x) <= 5.0f &&
                        std::fabs(io.MousePos.y - handle.y) <= 5.0f)
                    {
                        hit = { index, key.m_Time, side };
                    }
                }
            }
        }
    }
    pDraw->PopClipRect();
    NavigateTimeline(hovered, active);
    const bool overPlayhead = hovered && hit.m_Curve < 0 && !m_Dragging && IsOverPlayhead(io.MousePos.x);
    if (overPlayhead)
    {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
    {
        m_SelectedEvent = -1;
        if (hit.m_Curve >= 0)
        {
            if (hit.m_Handle == 0 && (!IsSelected(hit.m_Curve, hit.m_Time) || io.KeyShift))
            {
                if (!io.KeyShift)
                {
                    m_vSelection.clear();
                }
                m_vSelection.push_back({ hit.m_Curve, hit.m_Time });
            }
            m_DraggedHandle = hit.m_Handle;
            m_Dragging = hit.m_Handle == 0;
            m_DragStartX = io.MousePos.x;
            m_DragStartY = io.MousePos.y;
            m_DragDelta = 0.0f;
            m_DragValueDelta = 0.0f;
        }
        else if (overPlayhead)
        {
            BeginScrub(editor, clip, true);
        }
        else
        {
            m_vSelection.clear();
            m_DraggedHandle = 0;
        }
    }
    if (m_DraggedHandle != 0 && ImGui::IsMouseDown(ImGuiMouseButton_Left) && m_vSelection.size() == 1)
    {
        const SAnimationKeySelection& selection = m_vSelection.front();
        if (selection.m_Row >= 0 && selection.m_Row < static_cast<int>(clip.m_vCurves.size()))
        {
            for (quark::SAnimationKey& key : clip.m_vCurves[static_cast<size_t>(selection.m_Row)].m_vKeys)
            {
                if (std::fabs(key.m_Time - selection.m_Time) >= TIME_EPSILON)
                {
                    continue;
                }
                const float dx = (io.MousePos.x - TimeToX(key.m_Time)) * static_cast<float>(m_DraggedHandle);
                const float dy = yToValue(io.MousePos.y) - key.m_Value;
                if (dx > 1.0f)
                {
                    const float slope = dy / (dx / m_PixelsPerSecond) * static_cast<float>(m_DraggedHandle);
                    key.m_InTangent = slope;
                    key.m_OutTangent = slope;
                }
            }
        }
    }
    else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        m_DraggedHandle = 0;
    }
    if (m_Dragging)
    {
        const float deltaTime = (io.MousePos.x - m_DragStartX) / m_PixelsPerSecond;
        m_DragDelta = std::round(deltaTime * clip.m_SampleRate) / clip.m_SampleRate;
        m_DragValueDelta = yToValue(io.MousePos.y) - yToValue(m_DragStartY);
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            for (SAnimationKeySelection& selection : m_vSelection)
            {
                if (selection.m_Row < 0 || selection.m_Row >= static_cast<int>(clip.m_vCurves.size()))
                {
                    continue;
                }
                quark::SAnimationCurve& curve = clip.m_vCurves[static_cast<size_t>(selection.m_Row)];
                const auto it = std::find_if(curve.m_vKeys.begin(), curve.m_vKeys.end(),
                                             [&selection](const quark::SAnimationKey& key)
                                             {
                                                 return std::fabs(key.m_Time - selection.m_Time) < TIME_EPSILON;
                                             });
                if (it == curve.m_vKeys.end())
                {
                    continue;
                }
                quark::SAnimationKey key = *it;
                curve.m_vKeys.erase(it);
                key.m_Time = std::max(0.0f, key.m_Time + m_DragDelta);
                key.m_Value += m_DragValueDelta;
                InsertKey(curve, key);
                quark::animation_clip::RecalculateTangents(curve);
                selection.m_Time = key.m_Time;
            }
            m_Dragging = false;
            m_DragDelta = 0.0f;
            m_DragValueDelta = 0.0f;
        }
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
    {
        m_MenuRow = hit.m_Curve >= 0 ? hit.m_Curve : SUMMARY_ROW;
        m_MenuTime = hit.m_Curve >= 0 ? hit.m_Time
                                      : quark::animation_clip::SnapTime(clip, std::max(0.0f, XToTime(io.MousePos.x)));
        if (hit.m_Curve >= 0 && !IsSelected(hit.m_Curve, hit.m_Time))
        {
            m_vSelection = { { hit.m_Curve, hit.m_Time } };
        }
        ImGui::OpenPopup("##KeyMenu");
    }
}

void CAnimationWindow::DrawAddPropertyMenu(CEditor& editor, quark::SAnimationClip& clip)
{
    if (!ImGui::BeginPopup("##AddProperty"))
    {
        return;
    }
    const int rootIndex = GetRootIndex(editor);
    if (rootIndex < 0)
    {
        ImGui::TextDisabled("%s", lang.Word("animation_select_entity"));
        ImGui::EndPopup();
        return;
    }
    std::vector<int> vStack = { rootIndex };
    int guard = 0;
    while (!vStack.empty() && guard++ < 4096)
    {
        const int index = vStack.back();
        vStack.pop_back();
        const std::vector<int>& vChildren = editor.m_Scene.GetChildrenIndices(index);
        for (auto it = vChildren.rbegin(); it != vChildren.rend(); ++it)
        {
            vStack.push_back(*it);
        }
        std::string path;
        if (!quark::animation_bindings::MakePath(editor.m_Scene, rootIndex, index, path))
        {
            continue;
        }
        const std::vector<quark::EAnimationProperty> vProperties =
            quark::animation_bindings::ListProperties(editor.m_Scene, index);
        const CSpriteRendererComponent* pRenderer =
            editor.m_Scene.m_vEntities[static_cast<size_t>(index)].Get<CSpriteRendererComponent>();
        if (vProperties.empty() && !pRenderer)
        {
            continue;
        }
        const std::string entityLabel =
            (path.empty() ? editor.m_Scene.m_vEntities[static_cast<size_t>(index)].m_Name : path) + "##" + path;
        if (!ImGui::BeginMenu(entityLabel.c_str()))
        {
            continue;
        }
        std::string component;
        bool menuOpen = false;
        for (const quark::EAnimationProperty property : vProperties)
        {
            const std::string propertyComponent = quark::animation_clip::GetPropertyComponent(property);
            if (propertyComponent != component)
            {
                if (menuOpen)
                {
                    ImGui::EndMenu();
                }
                component = propertyComponent;
                menuOpen = ImGui::BeginMenu(component.c_str());
            }
            if (!menuOpen)
            {
                continue;
            }
            const bool exists = quark::animation_clip::FindCurve(clip, path, property) != nullptr;
            if (ImGui::MenuItem(quark::animation_clip::GetPropertyName(property), nullptr, false,
                                !exists &&
                                    clip.m_vCurves.size() < static_cast<size_t>(quark::animation_clip::MAX_CURVES)))
            {
                float value = 0.0f;
                quark::animation_bindings::Read(editor.m_Scene, index, property, value);
                quark::SAnimationCurve curve;
                curve.m_Path = path;
                curve.m_Property = property;
                quark::animation_clip::SetKey(curve, 0.0f, value);
                quark::animation_clip::SetKey(curve, ClipEnd(clip), value);
                quark::animation_clip::RecalculateTangents(curve);
                clip.m_vCurves.push_back(std::move(curve));
            }
        }
        if (menuOpen)
        {
            ImGui::EndMenu();
        }
        if (pRenderer)
        {
            const bool canAdd = clip.m_vSpriteKeys.empty();
            if (ImGui::MenuItem("Sprite Renderer.sprite", nullptr, false, canAdd))
            {
                clip.m_SpritePath = path;
                clip.m_vSpriteKeys.push_back({ 0.0f, pRenderer->m_Sprite, pRenderer->m_SpriteIndex });
            }
        }
        ImGui::EndMenu();
    }
    ImGui::EndPopup();
}

void CAnimationWindow::DrawKeyMenu(CEditor& editor, quark::SAnimationClip& clip)
{
    if (!ImGui::BeginPopup("##KeyMenu"))
    {
        return;
    }
    if (ImGui::MenuItem(lang.Word("animation_add_key"), nullptr, false, m_MenuRow != SUMMARY_ROW))
    {
        AddKey(editor, clip, m_MenuRow, m_MenuTime);
    }
    if (ImGui::MenuItem(lang.Word("animation_add_keyframe")))
    {
        AddKeyframe(editor, clip, m_MenuTime);
    }
    if (ImGui::MenuItem(lang.Word("copy"), "Ctrl+C", false, !m_vSelection.empty()))
    {
        m_Clipboard.CopyKeys(clip, m_vSelection);
    }
    if (ImGui::MenuItem(lang.Word("paste"), "Ctrl+V", false, !m_Clipboard.IsEmpty()))
    {
        Paste(clip, m_MenuTime);
    }
    if (ImGui::MenuItem(lang.Word("animation_delete_keys"), nullptr, false, !m_vSelection.empty()))
    {
        DeleteSelection(clip);
    }
    const bool hasCurveKeys = std::any_of(m_vSelection.begin(), m_vSelection.end(),
                                          [](const SAnimationKeySelection& selection)
                                          {
                                              return selection.m_Row >= 0;
                                          });
    if (hasCurveKeys)
    {
        ImGui::Separator();
        if (ImGui::MenuItem(lang.Word("animation_tangent_auto")))
        {
            SetTangentMode(clip, quark::EAnimationTangentMode::AUTO);
        }
        if (ImGui::MenuItem(lang.Word("animation_tangent_free")))
        {
            SetTangentMode(clip, quark::EAnimationTangentMode::FREE);
        }
        if (ImGui::MenuItem(lang.Word("animation_tangent_linear")))
        {
            SetTangentMode(clip, quark::EAnimationTangentMode::LINEAR);
        }
        if (ImGui::MenuItem(lang.Word("animation_tangent_constant")))
        {
            SetTangentMode(clip, quark::EAnimationTangentMode::CONSTANT);
        }
    }
    const bool hasSpriteKey = std::any_of(m_vSelection.begin(), m_vSelection.end(),
                                          [](const SAnimationKeySelection& selection)
                                          {
                                              return selection.m_Row == SPRITE_ROW;
                                          });
    if (hasSpriteKey && ImGui::MenuItem(lang.Word("animation_change_sprite")))
    {
        const float time = std::find_if(m_vSelection.begin(), m_vSelection.end(),
                                        [](const SAnimationKeySelection& selection)
                                        {
                                            return selection.m_Row == SPRITE_ROW;
                                        })
                               ->m_Time;
        const auto it = std::find_if(clip.m_vSpriteKeys.begin(), clip.m_vSpriteKeys.end(),
                                     [time](const quark::SSpriteKey& key)
                                     {
                                         return std::fabs(key.m_Time - time) < TIME_EPSILON;
                                     });
        m_SpriteKey = it != clip.m_vSpriteKeys.end() ? static_cast<int>(it - clip.m_vSpriteKeys.begin()) : -1;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        ImGui::OpenPopup("##SpritePicker");
        return;
    }
    ImGui::EndPopup();
}

void CAnimationWindow::DrawEventPopup(quark::SAnimationClip& clip)
{
    if (!ImGui::BeginPopup("##EventPopup"))
    {
        return;
    }
    if (m_SelectedEvent < 0 || m_SelectedEvent >= static_cast<int>(clip.m_vEvents.size()))
    {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    quark::SAnimationEvent& event = clip.m_vEvents[static_cast<size_t>(m_SelectedEvent)];
    ImGui::SeparatorText(lang.Word("animation_event"));
    ImGui::SetNextItemWidth(200.0f);
    if (ImGui::IsWindowAppearing())
    {
        ImGui::SetKeyboardFocusHere();
    }
    InputString(lang.Word("animation_function"), event.m_Function);
    ImGui::SetNextItemWidth(200.0f);
    ImGui::DragFloat("Float", &event.m_Float, 0.01f, 0.0f, 0.0f, "%g");
    ImGui::SetNextItemWidth(200.0f);
    ImGui::DragInt("Int", &event.m_Int);
    ImGui::SetNextItemWidth(200.0f);
    InputString("String", event.m_String);
    ImGui::SetNextItemWidth(200.0f);
    ImGui::DragFloat(lang.Word("animation_time"), &event.m_Time, 0.01f, 0.0f, quark::animation_clip::MAX_TIME, "%.3f");
    if (ImGui::Button(lang.Word("delete")))
    {
        clip.m_vEvents.erase(clip.m_vEvents.begin() + m_SelectedEvent);
        m_SelectedEvent = -1;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void CAnimationWindow::DrawSpritePopup(CEditor& editor, quark::SAnimationClip& clip)
{
    ImGui::SetNextWindowSize(ImVec2(340.0f, 0.0f));
    if (!ImGui::BeginPopup("##SpritePicker"))
    {
        return;
    }
    if (m_SpriteKey < 0 || m_SpriteKey >= static_cast<int>(clip.m_vSpriteKeys.size()))
    {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    quark::SSpriteKey& key = clip.m_vSpriteKeys[static_cast<size_t>(m_SpriteKey)];
    const std::string sheet = GetSpriteSheet(editor, clip, &key);
    const int count = quark::CSpriteSystem::Get().GetSpriteCount(sheet);
    if (count <= 0)
    {
        ImGui::TextDisabled("%s", lang.Word("pick_a_sliced_sprite_first"));
        ImGui::EndPopup();
        return;
    }
    constexpr float THUMBNAIL = 36.0f;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float buttonWidth = THUMBNAIL + ImGui::GetStyle().FramePadding.x * 2.0f;
    const int columns =
        std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (buttonWidth + spacing)));
    ImGui::BeginChild("##Sprites", ImVec2(0.0f, 180.0f), ImGuiChildFlags_Borders);
    for (int index = 0; index < count; ++index)
    {
        if (index % columns != 0)
        {
            ImGui::SameLine();
        }
        ImGui::PushID(index);
        const bool selected = index == key.m_Index;
        if (selected)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        }
        if (ImGui::Button("##Sprite", ImVec2(buttonWidth, buttonWidth)))
        {
            key.m_Index = index;
            ImGui::CloseCurrentPopup();
        }
        if (selected)
        {
            ImGui::PopStyleColor();
        }
        const ImVec2 min(ImGui::GetItemRectMin().x + 2.0f, ImGui::GetItemRectMin().y + 2.0f);
        DrawSprite(ImGui::GetWindowDrawList(), sheet, index, min,
                   ImVec2(ImGui::GetItemRectMax().x - 2.0f, ImGui::GetItemRectMax().y - 2.0f));
        ImGui::SetItemTooltip("%d", index);
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::EndPopup();
}

void CAnimationWindow::DrawTimeOverlay(const quark::SAnimationClip& clip, float top, float bottom, float right) const
{
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    const float clipEndX = std::max(TimeToX(quark::animation_clip::GetLength(clip)), m_TimelineLeft);
    if (clipEndX < right)
    {
        pDraw->AddRectFilled(ImVec2(clipEndX, top), ImVec2(right, bottom), COLOR_CLIP_END);
    }
}

void CAnimationWindow::DrawPlayhead(CEditor& editor, float top, float bottom, float right) const
{
    const float x = TimeToX(m_Time);
    if (x < m_TimelineLeft || x > right)
    {
        return;
    }
    const ImU32 color = editor.m_Ui.m_AnimatorPreview.IsRecording() ? COLOR_RECORD : COLOR_CURSOR;
    ImGui::GetWindowDrawList()->AddLine(ImVec2(x, top), ImVec2(x, bottom), color, PLAYHEAD_WIDTH);
}

void CAnimationWindow::DrawPlayheadHandle(CEditor& editor, float top, float right) const
{
    const float x = TimeToX(m_Time);
    if (x < m_TimelineLeft || x > right)
    {
        return;
    }
    const ImU32 color = editor.m_Ui.m_AnimatorPreview.IsRecording() ? COLOR_RECORD : COLOR_CURSOR;
    const float shoulder = top + RULER_HEIGHT * 0.5f;
    ImDrawList* pDraw = ImGui::GetWindowDrawList();
    pDraw->AddRectFilled(ImVec2(x - PLAYHEAD_GRAB, top), ImVec2(x + PLAYHEAD_GRAB, shoulder), color, 2.0f);
    pDraw->AddTriangleFilled(ImVec2(x - PLAYHEAD_GRAB, shoulder), ImVec2(x + PLAYHEAD_GRAB, shoulder),
                             ImVec2(x, shoulder + PLAYHEAD_GRAB), color);
}

void CAnimationWindow::NavigateTimeline(bool hovered, bool active)
{
    const ImGuiIO& io = ImGui::GetIO();
    if (hovered && io.MouseWheel != 0.0f)
    {
        if (io.KeyShift)
        {
            m_ViewStart = std::max(0.0f, m_ViewStart - io.MouseWheel * 40.0f / m_PixelsPerSecond);
        }
        else
        {
            const float pivot = XToTime(io.MousePos.x);
            m_PixelsPerSecond = std::clamp(m_PixelsPerSecond * (1.0f + io.MouseWheel * 0.15f), MIN_PIXELS_PER_SECOND,
                                           MAX_PIXELS_PER_SECOND);
            m_ViewStart = std::max(0.0f, m_ViewStart + pivot - XToTime(io.MousePos.x));
        }
    }
    if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f))
    {
        m_ViewStart = std::max(0.0f, m_ViewStart - io.MouseDelta.x / m_PixelsPerSecond);
    }
}

bool CAnimationWindow::IsOverPlayhead(float x) const
{
    return std::fabs(x - TimeToX(m_Time)) <= PLAYHEAD_GRAB;
}

void CAnimationWindow::BeginScrub(CEditor& editor, const quark::SAnimationClip& clip, bool keepOffset)
{
    const float x = ImGui::GetIO().MousePos.x;
    m_Scrubbing = true;
    m_ScrubOffset = keepOffset ? x - TimeToX(m_Time) : 0.0f;
    if (!keepOffset)
    {
        SetTime(editor, quark::animation_clip::SnapTime(clip, std::max(0.0f, XToTime(x))));
    }
}

void CAnimationWindow::UpdateScrub(CEditor& editor, const quark::SAnimationClip& clip, float width)
{
    if (!m_Scrubbing)
    {
        return;
    }
    const ImGuiIO& io = ImGui::GetIO();
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        m_Scrubbing = false;
        return;
    }
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    const float right = m_TimelineLeft + width;
    const float x = std::clamp(io.MousePos.x, m_TimelineLeft, right);
    const float overflow = io.MousePos.x - x;
    if (overflow != 0.0f)
    {
        m_ViewStart = std::max(0.0f, m_ViewStart + overflow * EDGE_SCROLL_SPEED * io.DeltaTime / m_PixelsPerSecond);
    }
    const float time = quark::animation_clip::SnapTime(clip, std::max(0.0f, XToTime(x - m_ScrubOffset)));
    if (std::fabs(time - m_Time) > TIME_EPSILON)
    {
        SetTime(editor, time);
    }
}

void CAnimationWindow::HandleShortcuts(CEditor& editor, quark::SAnimationClip& clip)
{
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
    {
        DeleteSelected(clip);
    }
    if (io.KeyCtrl)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_C, false))
        {
            CopySelection(clip);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_X, false))
        {
            CopySelection(clip);
            DeleteSelected(clip);
        }
        if (ImGui::IsKeyPressed(ImGuiKey_V, false))
        {
            Paste(clip, quark::animation_clip::SnapTime(clip, m_Time));
        }
        if (ImGui::IsKeyPressed(ImGuiKey_A, false))
        {
            SelectAll(clip);
        }
        return;
    }
    const float frameTime = 1.0f / std::max(clip.m_SampleRate, 1.0f);
    if (ImGui::IsKeyPressed(ImGuiKey_Comma))
    {
        SetTime(editor, io.KeyAlt ? NextKeyTime(clip, m_Time, false) : std::max(0.0f, m_Time - frameTime));
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Period))
    {
        SetTime(editor, io.KeyAlt ? NextKeyTime(clip, m_Time, true) : m_Time + frameTime);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_K, false))
    {
        AddKeyframe(editor, clip, m_Time);
    }
}

void CAnimationWindow::CopySelection(const quark::SAnimationClip& clip)
{
    if (!m_Clipboard.CopyKeys(clip, m_vSelection))
    {
        m_Clipboard.CopyEvent(clip, m_SelectedEvent);
    }
}

void CAnimationWindow::Paste(quark::SAnimationClip& clip, float time)
{
    if (m_Clipboard.IsEmpty())
    {
        return;
    }
    m_vSelection = m_Clipboard.PasteKeys(clip, time);
    m_SelectedEvent = m_Clipboard.PasteEvent(clip, time);
}

void CAnimationWindow::DeleteSelected(quark::SAnimationClip& clip)
{
    if (!m_vSelection.empty())
    {
        DeleteSelection(clip);
    }
    else if (m_SelectedEvent >= 0 && m_SelectedEvent < static_cast<int>(clip.m_vEvents.size()))
    {
        clip.m_vEvents.erase(clip.m_vEvents.begin() + m_SelectedEvent);
        m_SelectedEvent = -1;
    }
}

void CAnimationWindow::SelectAll(const quark::SAnimationClip& clip)
{
    m_vSelection.clear();
    m_SelectedEvent = -1;
    std::vector<float> vTimes;
    GetRowTimes(clip, SUMMARY_ROW, vTimes);
    for (const float time : vTimes)
    {
        SelectAtTime(clip, time, true);
    }
}

void CAnimationWindow::SetTime(CEditor& editor, float time)
{
    m_Time = std::clamp(std::isfinite(time) ? time : 0.0f, 0.0f, quark::animation_clip::MAX_TIME);
    if (m_EntityId >= 0 && !editor.m_IsPlaying)
    {
        m_Previewing = true;
    }
    if (editor.m_Ui.m_AnimatorPreview.IsActive())
    {
        editor.m_Ui.m_AnimatorPreview.SetPlaying(false);
        editor.m_Ui.m_AnimatorPreview.SetTime(m_Time);
    }
}

float CAnimationWindow::TimeToX(float time) const
{
    return m_TimelineLeft + 8.0f + (time - m_ViewStart) * m_PixelsPerSecond;
}

float CAnimationWindow::XToTime(float x) const
{
    return m_ViewStart + (x - m_TimelineLeft - 8.0f) / m_PixelsPerSecond;
}

void CAnimationWindow::GetRowTimes(const quark::SAnimationClip& clip, int row, std::vector<float>& vOutTimes) const
{
    vOutTimes.clear();
    if (row == SPRITE_ROW)
    {
        for (const quark::SSpriteKey& key : clip.m_vSpriteKeys)
        {
            vOutTimes.push_back(key.m_Time);
        }
        return;
    }
    if (row >= 0 && row < static_cast<int>(clip.m_vCurves.size()))
    {
        for (const quark::SAnimationKey& key : clip.m_vCurves[static_cast<size_t>(row)].m_vKeys)
        {
            vOutTimes.push_back(key.m_Time);
        }
        return;
    }
    if (row != SUMMARY_ROW)
    {
        return;
    }
    std::vector<float> vRowTimes;
    for (int i = SPRITE_ROW; i < static_cast<int>(clip.m_vCurves.size()); ++i)
    {
        GetRowTimes(clip, i, vRowTimes);
        for (const float time : vRowTimes)
        {
            if (std::none_of(vOutTimes.begin(), vOutTimes.end(),
                             [time](float existing)
                             {
                                 return std::fabs(existing - time) < TIME_EPSILON;
                             }))
            {
                vOutTimes.push_back(time);
            }
        }
    }
}

bool CAnimationWindow::IsSelected(int row, float time) const
{
    return std::any_of(m_vSelection.begin(), m_vSelection.end(),
                       [row, time](const SAnimationKeySelection& selection)
                       {
                           return selection.m_Row == row && std::fabs(selection.m_Time - time) < TIME_EPSILON;
                       });
}

void CAnimationWindow::SelectAtTime(const quark::SAnimationClip& clip, float time, bool additive)
{
    if (!additive)
    {
        m_vSelection.clear();
    }
    std::vector<float> vTimes;
    for (int row = SPRITE_ROW; row < static_cast<int>(clip.m_vCurves.size()); ++row)
    {
        GetRowTimes(clip, row, vTimes);
        for (const float candidate : vTimes)
        {
            if (std::fabs(candidate - time) < TIME_EPSILON && !IsSelected(row, candidate))
            {
                m_vSelection.push_back({ row, candidate });
            }
        }
    }
}

void CAnimationWindow::MoveSelection(quark::SAnimationClip& clip, float delta)
{
    std::vector<quark::SSpriteKey> vSprites;
    for (int row = SPRITE_ROW; row < static_cast<int>(clip.m_vCurves.size()); ++row)
    {
        if (row == SPRITE_ROW)
        {
            for (auto it = clip.m_vSpriteKeys.begin(); it != clip.m_vSpriteKeys.end();)
            {
                if (IsSelected(SPRITE_ROW, it->m_Time))
                {
                    vSprites.push_back(*it);
                    it = clip.m_vSpriteKeys.erase(it);
                }
                else
                {
                    ++it;
                }
            }
            for (quark::SSpriteKey key : vSprites)
            {
                key.m_Time = std::max(0.0f, key.m_Time + delta);
                InsertSpriteKey(clip, key);
            }
            continue;
        }
        quark::SAnimationCurve& curve = clip.m_vCurves[static_cast<size_t>(row)];
        std::vector<quark::SAnimationKey> vMoved;
        for (auto it = curve.m_vKeys.begin(); it != curve.m_vKeys.end();)
        {
            if (IsSelected(row, it->m_Time))
            {
                vMoved.push_back(*it);
                it = curve.m_vKeys.erase(it);
            }
            else
            {
                ++it;
            }
        }
        for (quark::SAnimationKey key : vMoved)
        {
            key.m_Time = std::max(0.0f, key.m_Time + delta);
            InsertKey(curve, key);
        }
        if (!vMoved.empty())
        {
            quark::animation_clip::RecalculateTangents(curve);
        }
    }
    for (SAnimationKeySelection& selection : m_vSelection)
    {
        selection.m_Time = std::max(0.0f, selection.m_Time + delta);
    }
}

void CAnimationWindow::DeleteSelection(quark::SAnimationClip& clip)
{
    std::erase_if(clip.m_vSpriteKeys,
                  [this](const quark::SSpriteKey& key)
                  {
                      return IsSelected(SPRITE_ROW, key.m_Time);
                  });
    for (int row = 0; row < static_cast<int>(clip.m_vCurves.size()); ++row)
    {
        quark::SAnimationCurve& curve = clip.m_vCurves[static_cast<size_t>(row)];
        const size_t before = curve.m_vKeys.size();
        std::erase_if(curve.m_vKeys,
                      [this, row](const quark::SAnimationKey& key)
                      {
                          return IsSelected(row, key.m_Time);
                      });
        if (curve.m_vKeys.size() != before)
        {
            quark::animation_clip::RecalculateTangents(curve);
        }
    }
    if (clip.m_vSpriteKeys.empty())
    {
        clip.m_SpritePath.clear();
    }
    m_vSelection.clear();
}

void CAnimationWindow::AddKeyframe(CEditor& editor, quark::SAnimationClip& clip, float time)
{
    const float snapped = quark::animation_clip::SnapTime(clip, time);
    for (int row = SPRITE_ROW; row < static_cast<int>(clip.m_vCurves.size()); ++row)
    {
        if (row != SPRITE_ROW || !clip.m_vSpriteKeys.empty())
        {
            AddKey(editor, clip, row, snapped);
        }
    }
}

void CAnimationWindow::AddKey(CEditor& editor, quark::SAnimationClip& clip, int row, float time)
{
    const int rootIndex = GetRootIndex(editor);
    if (row == SPRITE_ROW)
    {
        const quark::SSpriteKey* pKey = quark::animation_clip::EvaluateSprite(clip, time);
        const int target = quark::animation_bindings::ResolvePath(editor.m_Scene, rootIndex, clip.m_SpritePath);
        const CSpriteRendererComponent* pRenderer = target >= 0
            ? editor.m_Scene.m_vEntities[static_cast<size_t>(target)].Get<CSpriteRendererComponent>()
            : nullptr;
        if (pKey || pRenderer)
        {
            InsertSpriteKey(
                clip,
                { time, pKey ? pKey->m_Sprite : pRenderer->m_Sprite, pKey ? pKey->m_Index : pRenderer->m_SpriteIndex });
        }
        return;
    }
    if (row < 0 || row >= static_cast<int>(clip.m_vCurves.size()))
    {
        return;
    }
    quark::SAnimationCurve& curve = clip.m_vCurves[static_cast<size_t>(row)];
    float value = quark::animation_clip::Evaluate(curve, time);
    if (curve.m_vKeys.empty())
    {
        const int target = quark::animation_bindings::ResolvePath(editor.m_Scene, rootIndex, curve.m_Path);
        quark::animation_bindings::Read(editor.m_Scene, target, curve.m_Property, value);
    }
    quark::SAnimationKey key;
    key.m_Time = time;
    key.m_Value = value;
    InsertKey(curve, key);
    quark::animation_clip::RecalculateTangents(curve);
}

void CAnimationWindow::SetTangentMode(quark::SAnimationClip& clip, quark::EAnimationTangentMode mode)
{
    for (const SAnimationKeySelection& selection : m_vSelection)
    {
        if (selection.m_Row < 0 || selection.m_Row >= static_cast<int>(clip.m_vCurves.size()))
        {
            continue;
        }
        quark::SAnimationCurve& curve = clip.m_vCurves[static_cast<size_t>(selection.m_Row)];
        for (quark::SAnimationKey& key : curve.m_vKeys)
        {
            if (std::fabs(key.m_Time - selection.m_Time) < TIME_EPSILON)
            {
                key.m_Mode = mode;
            }
        }
        quark::animation_clip::RecalculateTangents(curve);
    }
}

float CAnimationWindow::NextKeyTime(const quark::SAnimationClip& clip, float time, bool forward) const
{
    std::vector<float> vTimes;
    GetRowTimes(clip, SUMMARY_ROW, vTimes);
    float result = forward ? quark::animation_clip::GetLength(clip) : 0.0f;
    for (const float candidate : vTimes)
    {
        if (forward && candidate > time + TIME_EPSILON)
        {
            result = std::min(result, candidate);
        }
        else if (!forward && candidate < time - TIME_EPSILON)
        {
            result = std::max(result, candidate);
        }
    }
    return result;
}

void CAnimationWindow::Commit(CEditor& editor, const quark::SAnimationClip& before, const quark::SAnimationClip& after)
{
    if (after != before)
    {
        animation_editor::EditMotion(editor, m_Source, m_Motion, after);
    }
}
