#include "editor/editor_components_ui.h"

#include "editor/editor_component_widgets.h"
#include "imgui.h"
#include "entity.h"
#include "editor/editor_animation_assets.h"
#include "engine/animation_assets.h"
#include "engine/animator.h"
#include "engine/sprite_system.h"
#include "editor/editor.h"
#include "language_manager.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#define lang CLanguageManager::Get()

using namespace component_widgets;

namespace
{
    bool AnimatorControllerField(CEditor& editor, std::string& controllerPath)
    {
        bool changed = false;
        const auto assign = [&](const std::string& path)
        {
            if (path != controllerPath)
            {
                controllerPath = path;
                changed = true;
            }
        };
        const std::string preview = controllerPath.empty() ? std::string(lang.Word("animator_none_controller"))
                                                           : std::filesystem::path(controllerPath).stem().string();
        if (ImGui::BeginCombo("##Controller", preview.c_str(), ImGuiComboFlags_HeightLarge))
        {
            std::vector<std::string>& vPaths = editor.m_Ui.m_Inspector.m_vAnimatorControllerPaths;
            if (ImGui::IsWindowAppearing())
            {
                animation_editor::ListProjectAssets(editor, animation_editor::CONTROLLER_EXTENSION, vPaths);
            }
            if (ImGui::Selectable(lang.Word("animator_none_controller"), controllerPath.empty()))
            {
                assign("");
            }
            if (!vPaths.empty())
            {
                ImGui::Separator();
            }
            for (const std::string& path : vPaths)
            {
                const std::string label = std::filesystem::path(path).stem().string() + "##" + path;
                if (ImGui::Selectable(label.c_str(), controllerPath == path))
                {
                    assign(path);
                }
                ImGui::SetItemTooltip("%s", path.c_str());
            }
            ImGui::EndCombo();
        }
        const std::filesystem::path& draggedAsset = editor.m_Ui.m_AssetBrowser.m_Drag.m_FilePath;
        const bool canDrop = editor.m_Ui.m_Layout.m_FileDragging && !draggedAsset.empty() &&
            quark::CAnimationAssets::IsControllerPath(draggedAsset.string());
        if (canDrop && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
        {
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                ImGui::GetColorU32(ImGuiCol_DragDropTarget),
                                                ImGui::GetStyle().FrameRounding, 2.0f);
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                assign(animation_editor::ToProjectPath(editor, draggedAsset));
            }
        }
        if (ImGui::IsItemHovered() && !controllerPath.empty())
        {
            ImGui::SetTooltip("%s", controllerPath.c_str());
        }
        return changed;
    }
} // anonymous

void CComponentUIHelper::DrawSpriteRendererComponent(CEditor& editor, CEntity& entity,
                                                     CSpriteRendererComponent* pRenderer)
{
    if (!pRenderer || !BeginPropertyGrid("##SpriteRendererProperties"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const std::string previousSprite = pRenderer->m_Sprite;
    PropertyTexture(grid, lang.Word("sprite"), pRenderer->m_Sprite, lang.Word("none_sprite"),
                    quark::CSpriteSystem::BUILTIN_SPRITES);
    if (pRenderer->m_Sprite != previousSprite)
    {
        pRenderer->m_SpriteIndex = 0;
    }
    const int spriteCount = quark::CSpriteSystem::Get().GetSpriteCount(pRenderer->m_Sprite);
    if (spriteCount > 1)
    {
        PropertyInt(grid, lang.Word("sprite_index"), pRenderer->m_SpriteIndex, 0, spriteCount - 1);
        ImGui::EndTable();
        int spriteIndex = pRenderer->m_SpriteIndex;
        if (DrawSpriteSheetPicker(pRenderer->m_Sprite, spriteIndex, spriteCount))
        {
            editor.SaveState();
            pRenderer->m_SpriteIndex = spriteIndex;
            grid.m_Changed = true;
        }
        if (!BeginPropertyGrid("##SpriteRendererDisplay"))
        {
            return;
        }
    }
    PropertyColor(grid, lang.Word("color"), pRenderer->m_Color);
    PropertyCheckbox(grid, lang.Word("flip_x"), pRenderer->m_FlipX);
    PropertyCheckbox(grid, lang.Word("flip_y"), pRenderer->m_FlipY);
    PropertySpacer();
    PropertySortingLayer(grid, pRenderer->m_SortingLayerId, pRenderer->m_OrderInLayer);
    ImGui::EndTable();
    if (!pRenderer->m_Sprite.empty() && spriteCount == 0)
    {
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1.0f), lang.Word("sprite_not_found_n"),
                           pRenderer->m_Sprite.c_str());
    }
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
    }
}

void CComponentUIHelper::DrawAnimatorComponent(CEditor& editor, CEntity& entity, CAnimatorComponent* pAnimator)
{
    if (!pAnimator)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    std::string controllerPath = pAnimator->m_ControllerPath;
    if (BeginPropertyGrid("##AnimatorProperties"))
    {
        const char* const apUpdateModes[] = { lang.Word("normal"), lang.Word("animator_animate_physics"),
                                              lang.Word("animator_unscaled_time") };
        const char* const apCullingModes[] = { lang.Word("animator_always_animate"),
                                               lang.Word("animator_cull_completely") };
        PropertyLabel(lang.Word("animator_controller"), 0);
        AnimatorControllerField(editor, controllerPath);
        PropertyEnum(grid, lang.Word("animator_update_mode"), pAnimator->m_UpdateMode, apUpdateModes,
                     IM_ARRAYSIZE(apUpdateModes));
        PropertyEnum(grid, lang.Word("animator_culling_mode"), pAnimator->m_CullingMode, apCullingModes,
                     IM_ARRAYSIZE(apCullingModes));
        PropertyFloat(grid, lang.Word("speed"), pAnimator->m_Speed, 0.01f, 0.0f, quark::animator::MAX_SPEED);
        PropertyCheckbox(grid, lang.Word("animator_apply_root_motion"), pAnimator->m_ApplyRootMotion);
        ImGui::EndTable();
    }
    if (controllerPath != pAnimator->m_ControllerPath)
    {
        editor.SaveState();
        pAnimator->m_ControllerPath = controllerPath;
        pAnimator->ResetRuntime();
        grid.m_Changed = true;
    }
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    if (pAnimator->m_ControllerPath.empty() && pAnimator->m_HasEmbeddedController)
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", lang.Word("animator_embedded_hint"));
        ImGui::PopTextWrapPos();
        if (ImGui::Button(lang.Word("animator_convert_to_assets"), ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)) &&
            animation_editor::ConvertEmbeddedToAssets(editor, entity.m_Id))
        {
            grid.m_Changed = true;
        }
    }
    else if (!pAnimator->m_ControllerPath.empty() && !pAnimator->GetController())
    {
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1.0f), "%s", lang.Word("animator_controller_missing"));
    }
    const SAnimatorSource source = animation_editor::SourceForEntity(editor, entity.m_Id);
    const quark::SAnimatorController* pController = animation_editor::GetController(editor, source);
    const float halfWidth = std::floor((ImGui::GetContentRegionAvail().x - spacing) * 0.5f);
    ImGui::BeginDisabled(!pController);
    if (ImGui::Button(lang.Word("animator_open"), ImVec2(halfWidth, 0.0f)))
    {
        editor.m_Ui.m_AnimatorWindow.Open(editor, source);
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, spacing);
    if (ImGui::Button(lang.Word("animation_open_window"), ImVec2(halfWidth, 0.0f)))
    {
        editor.m_Ui.m_AnimationWindow.m_Visible = true;
    }
    if (pController && !entity.Get<CSpriteRendererComponent>() &&
        !quark::animator::AnimatesSkeleton(*pController, CAnimatorComponent::GetResolver()))
    {
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1.0f), "%s",
                           lang.Word("add_a_sprite_renderer_the_animator_draws"));
    }
    if (editor.m_IsPlaying && pController && pAnimator->m_Runtime.m_Started)
    {
        for (int layer = 0; layer < static_cast<int>(pController->m_vLayers.size()); ++layer)
        {
            const quark::SAnimatorState* pState =
                quark::animator::GetCurrentState(*pController, pAnimator->m_Runtime, layer);
            const float normalized = quark::animator::GetStateNormalizedTime(*pController, pAnimator->m_Runtime, layer,
                                                                             CAnimatorComponent::GetResolver());
            ImGui::TextDisabled("%s: %s (%.2f)", pController->m_vLayers[static_cast<size_t>(layer)].m_Name.c_str(),
                                pState ? pState->m_Name.c_str() : "-", normalized);
        }
    }
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
    }
}

void CComponentUIHelper::DrawRigidbody2DComponent(CEditor& editor, CEntity& entity, CRigidbody2DComponent* pBody)
{
    if (!pBody || !BeginPropertyGrid("##Rigidbody2DProperties"))
    {
        return;
    }
    constexpr float VALUE_LIMIT = 1000000.0f;
    const char* const apBodyTypes[] = { lang.Word("dynamic"), lang.Word("rb_kinematic"), lang.Word("static") };
    const char* const apDetectionModes[] = { lang.Word("discrete"), lang.Word("continuous") };
    const char* const apInterpolationModes[] = { lang.Word("none"), lang.Word("interpolate"),
                                                 lang.Word("extrapolate") };
    SPropertyGrid grid{ &editor, &entity };
    PropertyEnum(grid, lang.Word("body_type"), pBody->m_BodyType, apBodyTypes, IM_ARRAYSIZE(apBodyTypes));
    if (pBody->m_BodyType == ERigidbody2DType::DYNAMIC)
    {
        PropertyFloat(grid, lang.Word("mass"), pBody->m_Mass, 0.05f, 0.0001f, VALUE_LIMIT);
        PropertyFloat(grid, lang.Word("linear_drag"), pBody->m_LinearDrag, 0.01f, 0.0f, VALUE_LIMIT);
        PropertyFloat(grid, lang.Word("angular_drag"), pBody->m_AngularDrag, 0.01f, 0.0f, VALUE_LIMIT);
        PropertyFloat(grid, lang.Word("gravity_scale"), pBody->m_GravityScale, 0.05f, -VALUE_LIMIT, VALUE_LIMIT);
    }
    if (pBody->m_BodyType != ERigidbody2DType::STATIC)
    {
        PropertyEnum(grid, lang.Word("collision_detection"), pBody->m_CollisionDetection, apDetectionModes,
                     IM_ARRAYSIZE(apDetectionModes));
        PropertyEnum(grid, lang.Word("interpolate"), pBody->m_Interpolate, apInterpolationModes,
                     IM_ARRAYSIZE(apInterpolationModes));
    }
    if (pBody->m_BodyType == ERigidbody2DType::DYNAMIC)
    {
        PropertyCheckbox(grid, lang.Word("freeze_position_x"), pBody->m_FreezePositionX);
        PropertyCheckbox(grid, lang.Word("freeze_position_y"), pBody->m_FreezePositionY);
        PropertyCheckbox(grid, lang.Word("freeze_rotation_z"), pBody->m_FreezeRotation);
    }
    ImGui::EndTable();
    if (editor.m_IsPlaying)
    {
        ImGui::TextDisabled(lang.Word("velocity_n_n_angular_nn"), pBody->m_Velocity.x, pBody->m_Velocity.y,
                            pBody->m_AngularVelocity, pBody->m_IsSleeping ? "  (sleeping)" : "");
    }
    if (grid.m_Changed)
    {
        pBody->WakeUp();
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawCollider2DComponent(CEditor& editor, CEntity& entity, CCollider2DComponent* pCollider)
{
    if (!pCollider || !BeginPropertyGrid("##Collider2DProperties"))
    {
        return;
    }
    constexpr float MIN_SIZE = 0.0001f;
    constexpr float MAX_SIZE = 1000000.0f;
    SPropertyGrid grid{ &editor, &entity };
    PropertyCheckbox(grid, lang.Word("is_trigger"), pCollider->m_IsTrigger);
    PropertyVec2(grid, lang.Word("slice_offset"), pCollider->m_Offset, 0.01f);
    if (pCollider->GetType() == COMPONENT_BOX_COLLIDER_2D)
    {
        Vec2& size = static_cast<CBoxCollider2DComponent*>(pCollider)->m_Size;
        if (PropertyVec2(grid, lang.Word("size"), size, 0.01f))
        {
            size = { std::max(size.x, MIN_SIZE), std::max(size.y, MIN_SIZE) };
        }
    }
    else if (pCollider->GetType() == COMPONENT_CIRCLE_COLLIDER_2D)
    {
        PropertyFloat(grid, lang.Word("radius"), static_cast<CCircleCollider2DComponent*>(pCollider)->m_Radius, 0.01f,
                      MIN_SIZE, MAX_SIZE);
    }
    PropertyFloat(grid, lang.Word("friction"), pCollider->m_Friction, 0.01f, 0.0f, MAX_SIZE);
    PropertySlider(grid, lang.Word("bounciness"), pCollider->m_Bounciness, 0.0f, 1.0f);
    ImGui::EndTable();
    const bool isTilemapCollider = pCollider->GetType() == COMPONENT_TILEMAP_COLLIDER_2D;
    if (isTilemapCollider && !entity.Get<CTilemapComponent>())
    {
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1.0f), "%s",
                           lang.Word("add_a_tilemap_to_this_object_to_use_this"));
    }
    if (!isTilemapCollider && entity.Get<CSpriteRendererComponent>() &&
        ImGui::Button(lang.Word("fit_to_sprite"), ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
    {
        editor.SaveState();
        grid.m_Changed |= FitColliderToSprite(entity, *pCollider);
    }
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
    }
}
