#include "editor/editor_components_ui.h"

#include "tex.h"
#include "editor/editor_component_commands.h"
#include "editor/editor_component_widgets.h"
#include "scripting/script_component.h"
#include "imgui.h"
#include "entity.h"
#include "engine/audio_system.h"
#include "editor/editor.h"
#include "application_plugin_bridge.h"
#include "language_manager.h"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#define lang CLanguageManager::Get()

using namespace component_widgets;

void CComponentUIHelper::DrawEntityInspector(CEditor& editor, CEntity& entity, Shader shader)
{
    ImGui::Spacing();

    if (entity.GetComponents())
    {
        auto pComponentsManager = entity.GetComponents();
        size_t componentCount = pComponentsManager->GetComponentCount();
        editor.m_Ui.m_Inspector.m_ComponentToRemove = -1;

        for (size_t i = 0; i < componentCount; ++i)
        {
            auto pComp = pComponentsManager->GetComponent(i);
            if (!pComp)
            {
                continue;
            }

            std::string tabLabel = pComp->GetTypeName();
            if (pComp->GetType() == COMPONENT_SCRIPT)
            {
                const auto* pScriptComp = static_cast<const CScriptComponent*>(pComp.get());
                if (pScriptComp && !pScriptComp->m_ScriptName.empty())
                {
                    std::string prettyName;
                    prettyName.reserve(pScriptComp->m_ScriptName.size() + 8);
                    for (size_t c = 0; c < pScriptComp->m_ScriptName.size(); ++c)
                    {
                        const char ch = pScriptComp->m_ScriptName[c];
                        if (c > 0 && ch >= 'A' && ch <= 'Z' && pScriptComp->m_ScriptName[c - 1] >= 'a' &&
                            pScriptComp->m_ScriptName[c - 1] <= 'z')
                        {
                            prettyName.push_back(' ');
                        }
                        prettyName.push_back(ch);
                    }
                    tabLabel = prettyName + " (Script)";
                }
            }
            ImGui::PushID(static_cast<int>(i));
            const EComponentType componentType = pComp->GetType();
            const bool canRemove = componentType != COMPONENT_TRANSFORM &&
                componentType != COMPONENT_UI_RECT_TRANSFORM && componentType != COMPONENT_MESH;
            const bool hasEnableToggle =
                componentType != COMPONENT_TRANSFORM && componentType != COMPONENT_UI_RECT_TRANSFORM;
            const ImGuiStyle& style = ImGui::GetStyle();
            const std::string headerLabel =
                std::string(hasEnableToggle ? "      " : "") + tabLabel + "###ComponentHeader";
            const float headerStartX = ImGui::GetCursorPosX();
            const bool open = ImGui::CollapsingHeader(headerLabel.c_str(),
                                                      ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
            const bool headerRightClicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);
            const float headerY = ImGui::GetItemRectMin().y;
            const float headerHeight = ImGui::GetItemRectSize().y;
            const float headerMaxX = ImGui::GetItemRectMax().x;
            const ImVec2 cursorAfterHeader = ImGui::GetCursorScreenPos();
            if (hasEnableToggle)
            {
                ImGui::SetCursorScreenPos(ImVec2(ImGui::GetWindowPos().x + headerStartX +
                                                     ImGui::GetTreeNodeToLabelSpacing() - ImGui::GetScrollX(),
                                                 headerY + (headerHeight - ImGui::GetFontSize()) * 0.5f));
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(style.FramePadding.x, 0.0f));
                bool isEnabled = pComp->m_Enabled;
                if (ImGui::Checkbox("##ComponentEnabled", &isEnabled))
                {
                    editor.SaveState();
                    pComp->m_Enabled = isEnabled;
                    editor.m_SceneDirty = true;
                }
                ImGui::PopStyleVar();
            }
            ImGui::SetCursorScreenPos(ImVec2(headerMaxX - headerHeight, headerY));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
            const bool menuClicked = ImGui::Button("...##ComponentMenu", ImVec2(headerHeight, headerHeight));
            ImGui::PopStyleVar();
            if (menuClicked || headerRightClicked)
            {
                ImGui::OpenPopup("##ComponentContextMenu");
            }
            ImGui::PopStyleColor();
            if (ImGui::BeginPopup("##ComponentContextMenu"))
            {
                if (ImGui::MenuItem(lang.Word("reset"), nullptr, false, CComponentCommands::CanReset(*pComp)))
                {
                    CComponentCommands::Request(editor, EComponentCommand::RESET, i);
                }
                ImGui::Separator();
                if (ImGui::MenuItem(lang.Word("remove_component"), nullptr, false, canRemove))
                {
                    editor.m_Ui.m_Inspector.m_ComponentToRemove = static_cast<int>(i);
                }
                if (ImGui::MenuItem(lang.Word("move_up"), nullptr, false, i > 0))
                {
                    editor.m_Ui.m_Inspector.m_ComponentToMove = static_cast<int>(i);
                    editor.m_Ui.m_Inspector.m_ComponentMoveDirection = -1;
                }
                if (ImGui::MenuItem(lang.Word("move_down"), nullptr, false, i + 1 < componentCount))
                {
                    editor.m_Ui.m_Inspector.m_ComponentToMove = static_cast<int>(i);
                    editor.m_Ui.m_Inspector.m_ComponentMoveDirection = 1;
                }
                ImGui::Separator();
                if (ImGui::MenuItem(lang.Word("copy_component")))
                {
                    CComponentCommands::Copy(editor, *pComp);
                }
                if (ImGui::MenuItem(lang.Word("paste_component_as_new"), nullptr, false,
                                    CComponentCommands::CanPasteAsNew(editor, entity)))
                {
                    CComponentCommands::Request(editor, EComponentCommand::PASTE_AS_NEW, i);
                }
                if (ImGui::MenuItem(lang.Word("paste_component_values"), nullptr, false,
                                    CComponentCommands::CanPasteValues(editor, *pComp)))
                {
                    CComponentCommands::Request(editor, EComponentCommand::PASTE_VALUES, i);
                }
                ImGui::EndPopup();
            }
            ImGui::SetCursorScreenPos(cursorAfterHeader);

            if (open)
            {
                ImGui::PushID("ComponentBody");
                ImGui::Spacing();

                switch (pComp->GetType())
                {
                    case COMPONENT_TRANSFORM:
                        DrawTransformComponent(editor, entity, static_cast<CTransformComponent*>(pComp.get()));
                        break;
                    case COMPONENT_MESH:
                        DrawMeshComponent(editor, entity, static_cast<CMeshComponent*>(pComp.get()));
                        break;
                    case COMPONENT_LIGHT:
                        DrawLightComponent(editor, entity, static_cast<CLightComponent*>(pComp.get()), shader);
                        break;
                    case COMPONENT_MATERIAL:
                        DrawMaterialComponent(editor, entity, static_cast<CMaterialComponent*>(pComp.get()));
                        break;
                    case COMPONENT_COLLISION:
                        DrawCollisionComponent(editor, entity, static_cast<CCollisionComponent*>(pComp.get()));
                        break;
                    case COMPONENT_RIGIDBODY:
                        DrawRigidbodyComponent(editor, entity, static_cast<CRigidbodyComponent*>(pComp.get()));
                        break;
                    case COMPONENT_CAMERA:
                        DrawCameraComponent(editor, entity, static_cast<CCameraComponent*>(pComp.get()));
                        break;
                    case COMPONENT_CUSTOM:
                        if (auto pText = std::dynamic_pointer_cast<CText3DComponent>(pComp))
                        {
                            Draw3dTextComponent(editor, entity, pText.get());
                        }
                        break;
                    case COMPONENT_TEXT:
                        DrawUiTextComponent(editor, entity, static_cast<CTextComponent*>(pComp.get()));
                        break;
                    case COMPONENT_UI_RECT_TRANSFORM:
                        DrawUiRectTransformComponent(editor, entity,
                                                     static_cast<CUiRectTransformComponent*>(pComp.get()));
                        break;
                    case COMPONENT_CANVAS:
                        DrawCanvasComponent(editor, entity, static_cast<CCanvasComponent*>(pComp.get()));
                        break;
                    case COMPONENT_IMAGE:
                        DrawImageComponent(editor, entity, static_cast<CImageComponent*>(pComp.get()));
                        break;
                    case COMPONENT_PANEL:
                        DrawPanelComponent(editor, entity, static_cast<CPanelComponent*>(pComp.get()));
                        break;
                    case COMPONENT_BUTTON:
                        DrawButtonComponent(editor, entity, static_cast<CButtonComponent*>(pComp.get()));
                        break;
                    case COMPONENT_SLIDER:
                        DrawSliderComponent(editor, entity, static_cast<CSliderComponent*>(pComp.get()));
                        break;
                    case COMPONENT_TOGGLE:
                        DrawToggleComponent(editor, entity, static_cast<CToggleComponent*>(pComp.get()));
                        break;
                    case COMPONENT_INPUT_FIELD:
                        DrawInputFieldComponent(editor, entity, static_cast<CInputFieldComponent*>(pComp.get()));
                        break;
                    case COMPONENT_DROPDOWN:
                        DrawDropdownComponent(editor, entity, static_cast<CDropdownComponent*>(pComp.get()));
                        break;
                    case COMPONENT_PROGRESS_BAR:
                        DrawProgressBarComponent(editor, entity, static_cast<CProgressBarComponent*>(pComp.get()));
                        break;
                    case COMPONENT_SCROLL_VIEW:
                        DrawScrollViewComponent(editor, entity, static_cast<CScrollViewComponent*>(pComp.get()));
                        break;
                    case COMPONENT_HORIZONTAL_LAYOUT:
                        DrawHorizontalLayoutComponent(editor, entity,
                                                      static_cast<CHorizontalLayoutComponent*>(pComp.get()));
                        break;
                    case COMPONENT_VERTICAL_LAYOUT:
                        DrawVerticalLayoutComponent(editor, entity,
                                                    static_cast<CVerticalLayoutComponent*>(pComp.get()));
                        break;
                    case COMPONENT_GRID_LAYOUT:
                        DrawGridLayoutComponent(editor, entity, static_cast<CGridLayoutComponent*>(pComp.get()));
                        break;
                    case COMPONENT_CANVAS_GROUP:
                        DrawCanvasGroupComponent(editor, entity, static_cast<CCanvasGroupComponent*>(pComp.get()));
                        break;
                    case COMPONENT_CANVAS_SCALER:
                        DrawCanvasScalerComponent(editor, entity, static_cast<CCanvasScalerComponent*>(pComp.get()));
                        break;
                    case COMPONENT_GRAPHIC_RAYCASTER:
                        DrawGraphicRaycasterComponent(editor, entity,
                                                      static_cast<CGraphicRaycasterComponent*>(pComp.get()));
                        break;
                    case COMPONENT_MASK:
                        DrawMaskComponent(editor, entity, static_cast<CMaskComponent*>(pComp.get()));
                        break;
                    case COMPONENT_RECT_MASK_2D:
                        DrawRectMask2DComponent(editor, entity, static_cast<CRectMask2DComponent*>(pComp.get()));
                        break;
                    case COMPONENT_PIXEL_PERFECT_CAMERA:
                        DrawPixelPerfectCameraComponent(editor, entity,
                                                        static_cast<CPixelPerfectCameraComponent*>(pComp.get()));
                        break;
                    case COMPONENT_AUDIO_SOURCE:
                        DrawAudioSourceComponent(editor, entity, static_cast<CAudioSourceComponent*>(pComp.get()));
                        break;
                    case COMPONENT_AUDIO_LISTENER:
                        break;
                    case COMPONENT_PARTICLE_SYSTEM:
                        DrawParticleSystemComponent(editor, entity,
                                                    static_cast<CParticleSystemComponent*>(pComp.get()));
                        break;
                    case COMPONENT_SPRITE_RENDERER:
                        DrawSpriteRendererComponent(editor, entity,
                                                    static_cast<CSpriteRendererComponent*>(pComp.get()));
                        break;
                    case COMPONENT_RIGIDBODY_2D:
                        DrawRigidbody2DComponent(editor, entity, static_cast<CRigidbody2DComponent*>(pComp.get()));
                        break;
                    case COMPONENT_TILEMAP:
                        DrawTilemapComponent(editor, entity, static_cast<CTilemapComponent*>(pComp.get()));
                        break;
                    case COMPONENT_LIGHT_2D:
                        DrawLight2DComponent(editor, entity, static_cast<CLight2DComponent*>(pComp.get()));
                        break;
                    case COMPONENT_SHADOW_CASTER_2D:
                        DrawShadowCaster2DComponent(editor, entity,
                                                    static_cast<CShadowCaster2DComponent*>(pComp.get()));
                        break;
                    case COMPONENT_ANIMATOR:
                        DrawAnimatorComponent(editor, entity, static_cast<CAnimatorComponent*>(pComp.get()));
                        break;
                    case COMPONENT_BOX_COLLIDER_2D:
                    case COMPONENT_CIRCLE_COLLIDER_2D:
                    case COMPONENT_TILEMAP_COLLIDER_2D:
                        DrawCollider2DComponent(editor, entity, static_cast<CCollider2DComponent*>(pComp.get()));
                        break;
                    case COMPONENT_ASPECT_RATIO_FITTER:
                        DrawAspectRatioFitterComponent(editor, entity,
                                                       static_cast<CAspectRatioFitterComponent*>(pComp.get()));
                        break;
                    case COMPONENT_CONTENT_SIZE_FITTER:
                        DrawContentSizeFitterComponent(editor, entity,
                                                       static_cast<CContentSizeFitterComponent*>(pComp.get()));
                        break;
                    case COMPONENT_LAYOUT_ELEMENT:
                        DrawLayoutElementComponent(editor, entity, static_cast<CLayoutElementComponent*>(pComp.get()));
                        break;
                    case COMPONENT_SHADOW:
                    {
                        auto* pShadow = static_cast<CShadowComponent*>(pComp.get());
                        DrawEffectComponent(editor, entity, pShadow->m_EffectColor, pShadow->m_EffectDistance,
                                            pShadow->m_UseGraphicAlpha);
                        break;
                    }
                    case COMPONENT_OUTLINE:
                    {
                        auto* pOutline = static_cast<COutlineComponent*>(pComp.get());
                        DrawEffectComponent(editor, entity, pOutline->m_EffectColor, pOutline->m_EffectDistance,
                                            pOutline->m_UseGraphicAlpha);
                        break;
                    }
                    case COMPONENT_TOGGLE_GROUP:
                        DrawToggleGroupComponent(editor, entity, static_cast<CToggleGroupComponent*>(pComp.get()));
                        break;
                    case COMPONENT_EVENT_TRIGGER:
                        DrawEventTriggerComponent(editor, entity, static_cast<CEventTriggerComponent*>(pComp.get()));
                        break;
                    case COMPONENT_SCRIPT:
                        DrawScriptComponent(editor, entity, static_cast<CScriptComponent*>(pComp.get()));
                        break;
                    default:
                        break;
                }

                ImGui::Spacing();
                ImGui::PopID();
            }
            ImGui::PopID();
            ImGui::Spacing();
            ImGui::Separator();
        }

        ImGui::Spacing();
        if (ImGui::Button(lang.Word("add_component"), ImVec2(-1, 0)))
        {
            ImGui::OpenPopup("AddComponentPopup");
        }

        if (ImGui::BeginPopup("AddComponentPopup", ImGuiWindowFlags_NoNavInputs))
        {
            DrawAddComponentPopup(editor, entity);
            ImGui::EndPopup();
        }

        if (editor.m_Ui.m_Inspector.m_ComponentToRemove != -1)
        {
            const int componentToRemove = editor.m_Ui.m_Inspector.m_ComponentToRemove;
            const int entityIndex = static_cast<int>(&entity - editor.m_Scene.m_vEntities.data());
            editor.SaveState();
            std::shared_ptr<IComponent> pComp = pComponentsManager->GetComponent(componentToRemove);

            if (pComp && pComp->GetType() == COMPONENT_LIGHT)
            {
                auto* pLight = static_cast<CLightComponent*>(pComp.get());
                if (pLight->m_Created)
                {
                    pLight->m_Light.m_Enabled = false;

                    if (pLight->m_Light.m_Id != -1)
                    {
                        UpdateLighting(shader, pLight->m_Light);
                        editor.m_Lights.Free(pLight->m_Light.m_Id);
                    }
                }
            }

            pComponentsManager->RemoveComponent(componentToRemove);
            editor.m_Ui.m_Inspector.m_ComponentToRemove = -1;
        }

        SInspectorUiState& inspectorState = editor.m_Ui.m_Inspector;
        if (inspectorState.m_ComponentToMove >= 0)
        {
            const int fromIndex = inspectorState.m_ComponentToMove;
            const int toIndex = fromIndex + inspectorState.m_ComponentMoveDirection;
            inspectorState.m_ComponentToMove = -1;
            inspectorState.m_ComponentMoveDirection = 0;
            if (toIndex >= 0 && toIndex < static_cast<int>(pComponentsManager->GetComponentCount()))
            {
                editor.SaveState();
                pComponentsManager->SwapComponents(static_cast<size_t>(fromIndex), static_cast<size_t>(toIndex));
                editor.m_SceneDirty = true;
            }
        }
    }
}

void CComponentUIHelper::DrawTransformComponent(CEditor& editor, CEntity& entity, CTransformComponent* pTransform)
{
    if (!pTransform)
    {
        return;
    }

    const auto trackTransformEdit = [&]()
    {
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
    };

    float aPosition[3] = { pTransform->m_Position.x, pTransform->m_Position.y, pTransform->m_Position.z };
    float aRotation[3] = { pTransform->m_Rotation.x, pTransform->m_Rotation.y, pTransform->m_Rotation.z };
    float aScale[3] = { pTransform->m_Scale.x, pTransform->m_Scale.y, pTransform->m_Scale.z };

    if (ImGui::DragFloat3(lang.Word("position"), aPosition, 0.1f))
    {
        pTransform->ClearLocalMatrixOverride();
        pTransform->m_Position = Vec3(aPosition[0], aPosition[1], aPosition[2]);
        DispatchPluginEvent(PLUGIN_EVENT_TRANSFORM_CHANGED,
                            static_cast<int>(&entity - editor.m_Scene.m_vEntities.data()));
        CEntityTextureService::MarkEntityBoundsDirty(&entity);
    }
    trackTransformEdit();

    if (ImGui::DragFloat3(lang.Word("rotation"), aRotation, 1.0f))
    {
        pTransform->ClearLocalMatrixOverride();
        pTransform->m_Rotation = Vec3(aRotation[0], aRotation[1], aRotation[2]);
        DispatchPluginEvent(PLUGIN_EVENT_TRANSFORM_CHANGED,
                            static_cast<int>(&entity - editor.m_Scene.m_vEntities.data()));
        CEntityTextureService::MarkEntityBoundsDirty(&entity);
    }
    trackTransformEdit();

    if (ImGui::DragFloat3(lang.Word("scale"), aScale, 0.1f))
    {
        const Vec3 previousScale = pTransform->m_Scale;
        pTransform->ClearLocalMatrixOverride();
        pTransform->m_Scale = Vec3(aScale[0], aScale[1], aScale[2]);
        DispatchPluginEvent(PLUGIN_EVENT_TRANSFORM_CHANGED,
                            static_cast<int>(&entity - editor.m_Scene.m_vEntities.data()));
        CEntityTextureService::MarkEntityBoundsDirty(&entity);
        CEntityTextureService::MarkEntityUVDirty(&entity);
        CEntityTextureService::EnableWorldUvOnStretch(&entity, previousScale);
    }
    trackTransformEdit();
}

namespace
{
    bool PropertyAudioClip(SPropertyGrid& grid, const char* pLabel, std::string& clipPath, int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        CEditor& editor = *grid.m_pEditor;
        quark::CAudioSystem& audio = quark::CAudioSystem::Get();
        const bool previewing = audio.IsPreviewPlaying(clipPath);
        const std::string preview = clipPath.empty() ? std::string(lang.Word("none_audio_clip"))
                                                     : std::filesystem::path(clipPath).stem().string();
        const ImGuiStyle& style = ImGui::GetStyle();
        const float spacing = style.ItemInnerSpacing.x;
        const float browseWidth = ImGui::CalcTextSize("...").x + style.FramePadding.x * 2.0f;
        const float previewWidth = ImGui::CalcTextSize(lang.Word("stop")).x + style.FramePadding.x * 2.0f;
        ImGui::SetNextItemWidth(
            std::max(40.0f, ImGui::GetContentRegionAvail().x - browseWidth - previewWidth - spacing * 2.0f));
        bool changed = false;
        const auto assign = [&](const std::string& newPath)
        {
            if (newPath != clipPath)
            {
                editor.SaveState();
                audio.StopPreview();
                clipPath = newPath;
                changed = true;
            }
        };
        if (ImGui::BeginCombo("##clip", preview.c_str(), ImGuiComboFlags_HeightLarge))
        {
            std::vector<std::string>& vClips = editor.m_Ui.m_Inspector.m_vAudioClipPaths;
            if (ImGui::IsWindowAppearing())
            {
                RefreshProjectFiles(editor, vClips, &quark::audio::IsSupportedClipExtension);
            }
            if (ImGui::Selectable(lang.Word("none_audio_clip"), clipPath.empty()))
            {
                assign("");
            }
            if (!vClips.empty())
            {
                ImGui::Separator();
            }
            for (const std::string& path : vClips)
            {
                const std::string relative = ToResourceRelativePath(editor, path);
                const std::string itemLabel = std::filesystem::path(path).filename().string() + "##" + path;
                if (ImGui::Selectable(itemLabel.c_str(), clipPath == relative))
                {
                    assign(relative);
                }
                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip("%s", relative.c_str());
                }
            }
            ImGui::EndCombo();
        }
        const std::filesystem::path& draggedAsset = editor.m_Ui.m_AssetBrowser.m_Drag.m_FilePath;
        const bool canDrop = editor.m_Ui.m_Layout.m_FileDragging && !draggedAsset.empty() &&
            quark::audio::IsSupportedClipExtension(draggedAsset.extension().string());
        if (canDrop && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
        {
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                ImGui::GetColorU32(ImGuiCol_DragDropTarget), style.FrameRounding, 2.0f);
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                assign(ToResourceRelativePath(editor, draggedAsset));
            }
        }
        if (ImGui::IsItemHovered() && !clipPath.empty())
        {
            ImGui::SetTooltip("%s", clipPath.c_str());
        }
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button("..."))
        {
            const std::string browsed =
                BrowseForFileDialog("Audio Files (*.wav)", "Audio Files (*.wav)\0*.wav\0All Files (*.*)\0*.*\0");
            if (!browsed.empty())
            {
                assign(ToResourceRelativePath(editor, browsed));
            }
        }
        ImGui::SameLine(0.0f, spacing);
        ImGui::BeginDisabled(clipPath.empty());
        if (ImGui::Button(previewing ? lang.Word("stop") : lang.Word("play"), ImVec2(previewWidth, 0.0f)))
        {
            if (previewing)
            {
                audio.StopPreview();
            }
            else
            {
                audio.PlayPreview(clipPath);
            }
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        {
            ImGui::SetTooltip("%s", lang.Word("preview_the_clip"));
        }
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    void DrawPostProcess(SPropertyGrid& grid, quark::SPostProcessSettings& settings)
    {
        constexpr float ADJUSTMENT = quark::post_process::MAX_ADJUSTMENT;
        constexpr float HUE_SHIFT = quark::post_process::MAX_HUE_SHIFT;
        constexpr float EXPOSURE = quark::post_process::MAX_EXPOSURE;
        if (BeginPropertyGrid("##CameraPostProcess"))
        {
            const char* const apToneMappings[] = { lang.Word("project_settings"), lang.Word("none"), "ACES",
                                                   lang.Word("neutral"), "Reinhard" };
            PropertyEnum(grid, lang.Word("tone_mapping"), settings.m_ToneMapping, apToneMappings,
                         IM_ARRAYSIZE(apToneMappings), 1);
            PropertySlider(grid, lang.Word("chromatic_aberration"), settings.m_ChromaticAberration, 0.0f, 1.0f, 1);
            ImGui::EndTable();
        }
        if (ImGui::TreeNodeEx(lang.Word("color_adjustments"),
                              ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (BeginPropertyGrid("##CameraColorAdjustments"))
            {
                PropertyFloat(grid, lang.Word("post_exposure"), settings.m_PostExposure, 0.02f, -EXPOSURE, EXPOSURE);
                PropertySlider(grid, lang.Word("contrast"), settings.m_Contrast, -ADJUSTMENT, ADJUSTMENT);
                PropertyColor(grid, lang.Word("color_filter"), settings.m_ColorFilter);
                PropertySlider(grid, lang.Word("hue_shift"), settings.m_HueShift, -HUE_SHIFT, HUE_SHIFT);
                PropertySlider(grid, lang.Word("saturation"), settings.m_Saturation, -ADJUSTMENT, ADJUSTMENT);
                PropertySlider(grid, lang.Word("temperature"), settings.m_Temperature, -ADJUSTMENT, ADJUSTMENT);
                PropertySlider(grid, lang.Word("tint"), settings.m_Tint, -ADJUSTMENT, ADJUSTMENT);
                ImGui::EndTable();
            }
            ImGui::TreePop();
        }
        if (ImGui::TreeNodeEx(lang.Word("vignette"),
                              ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (BeginPropertyGrid("##CameraVignette"))
            {
                PropertyColor(grid, lang.Word("color"), settings.m_VignetteColor);
                PropertySlider(grid, lang.Word("intensity"), settings.m_VignetteIntensity, 0.0f, 1.0f);
                PropertySlider(grid, lang.Word("smoothness"), settings.m_VignetteSmoothness,
                               quark::post_process::MIN_VIGNETTE_SMOOTHNESS, 1.0f);
                ImGui::EndTable();
            }
            ImGui::TreePop();
        }
    }
} // anonymous

void CComponentUIHelper::DrawCameraComponent(CEditor& editor, CEntity& entity, CCameraComponent* pCamera)
{
    if (!pCamera || !BeginPropertyGrid("##Camera"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const char* const apClearFlags[] = { lang.Word("skybox"), lang.Word("solid_color") };
    PropertyEnum(grid, lang.Word("clear_flags"), pCamera->m_ClearFlags, apClearFlags, IM_ARRAYSIZE(apClearFlags));
    if (pCamera->m_ClearFlags == ECameraClearFlags::SOLID_COLOR)
    {
        PropertyColor(grid, lang.Word("background"), pCamera->m_BackgroundColor);
    }
    PropertySpacer();
    const char* const apProjections[] = { lang.Word("perspective"), lang.Word("orthographic") };
    PropertyEnum(grid, lang.Word("projection"), pCamera->m_Projection, apProjections, IM_ARRAYSIZE(apProjections));
    if (pCamera->IsOrthographic())
    {
        PropertyFloat(grid, lang.Word("size"), pCamera->m_OrthographicSize, 0.05f, 0.01f, 100000.0f, 1);
    }
    else
    {
        PropertySlider(grid, lang.Word("field_of_view"), pCamera->m_FieldOfView, 1.0f, 179.0f, 1);
    }
    PropertyDisplay(grid, pCamera->m_TargetDisplay);
    PropertySpacer();
    PropertyCheckbox(grid, lang.Word("post_processing"), pCamera->m_PostProcess.m_Enabled);
    ImGui::EndTable();
    if (pCamera->m_PostProcess.m_Enabled)
    {
        DrawPostProcess(grid, pCamera->m_PostProcess);
    }
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawPixelPerfectCameraComponent(CEditor& editor, CEntity& entity,
                                                         CPixelPerfectCameraComponent* pPixelPerfect)
{
    if (!pPixelPerfect || !BeginPropertyGrid("##PixelPerfectCamera"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyLabel(lang.Word("reference_resolution"), 0);
    ImGui::PushID("ReferenceResolution");
    int aResolution[2] = { pPixelPerfect->m_ReferenceResolutionX, pPixelPerfect->m_ReferenceResolutionY };
    if (ImGui::DragInt2("##reference_resolution", aResolution, 1.0f, 1, 16384))
    {
        pPixelPerfect->m_ReferenceResolutionX = std::max(1, aResolution[0]);
        pPixelPerfect->m_ReferenceResolutionY = std::max(1, aResolution[1]);
        grid.m_Changed = true;
    }
    TrackActivation(grid);
    ImGui::PopID();
    const char* const apCropFrames[] = { lang.Word("none"), lang.Word("pillarbox"), lang.Word("letterbox"),
                                         lang.Word("windowbox"), lang.Word("stretch_fill") };
    PropertyEnum(grid, lang.Word("crop_frame"), pPixelPerfect->m_CropFrame, apCropFrames, IM_ARRAYSIZE(apCropFrames));
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawAudioSourceComponent(CEditor& editor, CEntity& entity, CAudioSourceComponent* pAudio)
{
    if (!pAudio || !BeginPropertyGrid("##AudioSource"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyAudioClip(grid, lang.Word("audioclip"), pAudio->m_Clip);
    PropertyCheckbox(grid, lang.Word("mute"), pAudio->m_Mute);
    PropertyCheckbox(grid, lang.Word("play_on_awake"), pAudio->m_PlayOnAwake);
    PropertyCheckbox(grid, lang.Word("loop"), pAudio->m_Loop);
    PropertySlider(grid, lang.Word("volume"), pAudio->m_Volume, 0.0f, 1.0f);
    PropertySlider(grid, lang.Word("pitch"), pAudio->m_Pitch, CAudioSourceComponent::MIN_PITCH,
                   CAudioSourceComponent::MAX_PITCH);
    PropertySlider(grid, lang.Word("stereo_pan"), pAudio->m_StereoPan, -1.0f, 1.0f);
    PropertySlider(grid, lang.Word("spatial_blend"), pAudio->m_SpatialBlend, 0.0f, 1.0f);
    ImGui::EndTable();

    if (ImGui::TreeNodeEx(lang.Word("n3d_sound_settings"), ImGuiTreeNodeFlags_SpanAvailWidth))
    {
        if (BeginPropertyGrid("##AudioSource3D"))
        {
            const char* const apRolloffModes[] = { lang.Word("logarithmic_rolloff"), lang.Word("linear_rolloff") };
            PropertyEnum(grid, lang.Word("volume_rolloff"), pAudio->m_RolloffMode, apRolloffModes,
                         IM_ARRAYSIZE(apRolloffModes));
            if (PropertyFloat(grid, lang.Word("min_distance"), pAudio->m_MinDistance, 0.1f, 0.0f, 1000000.0f))
            {
                pAudio->m_MaxDistance = std::max(pAudio->m_MaxDistance, pAudio->m_MinDistance);
            }
            if (PropertyFloat(grid, lang.Word("max_distance"), pAudio->m_MaxDistance, 0.5f, 0.0f, 1000000.0f))
            {
                pAudio->m_MaxDistance = std::max(pAudio->m_MaxDistance, pAudio->m_MinDistance);
            }
            ImGui::EndTable();
        }
        ImGui::TreePop();
    }
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}
