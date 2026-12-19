#include "tex.h"
#include "editor/editor_components_ui.h"
#include "editor/editor_curve_widgets.h"
#include "scripting/script_component.h"
#include "scripting/script_engine.h"
#include "editor/editor_utils.h"
#include "editor/editor_scene_drop.h"
#include "editor/editor_theme.h"
#include "editor/editor_tilemap_brush.h"
#include "editor/editor_viewers.h"
#include "editor/editor_desktop.h"
#include "imgui.h"
#include "text_mesh.h"
#include "models.h"
#include "entity.h"
#include "engine/animator.h"
#include "engine/audio_system.h"
#include "engine/particle_settings.h"
#include "engine/physics_world.h"
#include "engine/sorting_layers.h"
#include "engine/sprite_geometry.h"
#include "engine/sprite_system.h"
#include "engine/transform.h"
#include "engine/scene_runtime.h"
#include "editor/editor.h"
#include "application_plugin_bridge.h"
#include "language_manager.h"
#include "qcImGui.h"
#include "engine/canvas_system.h"
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <filesystem>
#include <functional>
#include <span>
#include <cstdio>
#include <cstring>
#include <string>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define NOGDI
#define NOUSER
#include <windows.h>
#undef CloseWindow
#undef ShowCursor
#undef Rectangle
#endif
#define lang CLanguageManager::Get()

namespace
{
    std::string BrowseForFileDialog(const char* pFilterLabel, const char* pFilter)
    {
        return CDesktopIntegration::OpenFileDialog(pFilterLabel, pFilter);
    }
} // anonymous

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
            if (menuClicked)
            {
                ImGui::OpenPopup("##ComponentContextMenu");
            }
            ImGui::PopStyleColor();
            if (ImGui::BeginPopup("##ComponentContextMenu"))
            {
                const bool canReset = componentType >= COMPONENT_TEXT && componentType <= COMPONENT_ANIMATOR &&
                    componentType != COMPONENT_UI;
                if (ImGui::MenuItem(lang.Word("reset"), nullptr, false, canReset))
                {
                    editor.m_Ui.m_Inspector.m_ComponentToReset = static_cast<int>(i);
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
                    case COMPONENT_UI:
                        DrawUiComponent(editor, entity, static_cast<CUiComponent*>(pComp.get()));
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
        if (inspectorState.m_ComponentToReset >= 0)
        {
            const size_t resetIndex = static_cast<size_t>(inspectorState.m_ComponentToReset);
            inspectorState.m_ComponentToReset = -1;
            std::shared_ptr<IComponent> pCurrent = pComponentsManager->GetComponent(resetIndex);
            std::shared_ptr<IComponent> pFresh =
                pCurrent ? editor.m_ComponentFactories.Create(pCurrent->GetTypeName()) : nullptr;
            if (pFresh && pFresh->GetType() == pCurrent->GetType())
            {
                editor.SaveState();
                PrepareAddedUiComponent(entity, *pFresh);
                pComponentsManager->ReplaceComponent(resetIndex, pFresh);
                editor.m_SceneDirty = true;
            }
        }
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

void CComponentUIHelper::DrawMeshComponent(CEditor& editor, CEntity& entity, CMeshComponent* pMesh)
{
    SVertexEditState& edit = editor.m_Ui.m_VertexEdit;

    if (!pMesh)
    {
        return;
    }

    ImGui::Text("%s", lang.Word("mesh_config"));
    ImGui::Spacing();

    if (pMesh->m_pAsset)
    {
        ImGui::Text("%s: %s", lang.Word("asset"), pMesh->m_pAsset->m_Name.c_str());
    }
    else
    {
        ImGui::Text("%s: %s", lang.Word("asset"), lang.Word("none"));
    }

    const char* apObjectTypeNames[] = { lang.Word("cube"),     lang.Word("sphere"),     lang.Word("cone"),
                                        lang.Word("cylinder"), lang.Word("hemisphere"), lang.Word("torus"),
                                        lang.Word("capsule") };

    int currentObjectTypeIndex = static_cast<int>(pMesh->m_Type);
    bool isProceduralAsset = pMesh->m_pAsset && pMesh->m_pAsset->m_IsProcedural;

    if (!isProceduralAsset)
    {
        ImGui::Text(lang.Word("mesh_type"), pMesh->m_AssetName.c_str());
        ImGui::BeginDisabled();
    }

    if (ImGui::Combo(lang.Word("mesh_type_combo"), &currentObjectTypeIndex, apObjectTypeNames,
                     IM_ARRAYSIZE(apObjectTypeNames)))
    {
        if (currentObjectTypeIndex != static_cast<int>(pMesh->m_Type))
        {
            editor.SaveState();
            EObjectType newType = static_cast<EObjectType>(currentObjectTypeIndex);

            CModelAsset* pNewAsset = nullptr;
            for (auto& assetEntry : editor.m_Assets.Models())
            {
                if (assetEntry.m_IsProcedural && assetEntry.m_Type == newType)
                {
                    pNewAsset = &assetEntry;
                    break;
                }
            }

            if (pNewAsset)
            {
                pMesh->m_Type = newType;
                pMesh->m_pAsset = pNewAsset;
                pMesh->m_AssetName = pNewAsset->m_Name;
                CModelService::UpdateModel(&entity, editor.m_Text);
                CEntityTextureService::MarkEntityBoundsDirty(&entity);
                CEntityTextureService::MarkEntityUVDirty(&entity);
                CEntityTextureService::StoreUV(&entity);
                CEntityTextureService::StoreMaterialTextures(&entity);
            }
        }
    }

    if (!isProceduralAsset)
    {
        ImGui::EndDisabled();
    }

    if (pMesh->m_pAsset && pMesh->m_pAsset->m_IsProcedural)
    {
        if (ImGui::DragInt(lang.Word("segments"), &pMesh->m_Segments, 1, 3, 100))
        {
            editor.SaveState();
            CModelService::UpdateModel(&entity, editor.m_Text);
            CEntityTextureService::StoreUV(&entity);
            CEntityTextureService::StoreMaterialTextures(&entity);
            CEntityTextureService::MarkEntityBoundsDirty(&entity);
            CEntityTextureService::MarkEntityUVDirty(&entity);
        }
    }
    else
    {
        ImGui::Text(lang.Word("segments_loaded"), pMesh->m_Segments);
    }

    ImGui::Separator();

    if (ImGui::Checkbox(lang.Word("vertex_gizmo"), &pMesh->m_VertexGizmo))
    {
        if (pMesh->m_VertexGizmo && pMesh->m_EditableMesh.m_vVertices.empty() && HasValidModelData(pMesh->m_Model))
        {
            pMesh->m_EditableMesh.m_vVertices.clear();
            pMesh->m_EditableMesh.m_vTriangles.clear();
            pMesh->m_IsEditableMesh = true;

            const Mesh& m = pMesh->m_Model.meshes[0];

            std::vector<int> vRemap(m.vertexCount, -1);
            for (int i = 0; i < m.vertexCount; i++)
            {
                Vec3 pos = { m.vertices[i * 3 + 0], m.vertices[i * 3 + 1], m.vertices[i * 3 + 2] };

                vRemap[i] = (int)pMesh->m_EditableMesh.m_vVertices.size();
                SEditableVertex ev;
                ev.m_Position = pos;
                if (m.texcoords)
                {
                    ev.m_U = m.texcoords[i * 2 + 0];
                    ev.m_V = m.texcoords[i * 2 + 1];
                }
                pMesh->m_EditableMesh.m_vVertices.push_back(ev);
            }

            for (int t = 0; t < m.triangleCount; t++)
            {
                int ia, ib, ic;
                if (m.indices)
                {
                    ia = m.indices[t * 3 + 0];
                    ib = m.indices[t * 3 + 1];
                    ic = m.indices[t * 3 + 2];
                }
                else
                {
                    ia = t * 3 + 0;
                    ib = t * 3 + 1;
                    ic = t * 3 + 2;
                }

                if (ia >= m.vertexCount || ib >= m.vertexCount || ic >= m.vertexCount)
                {
                    continue;
                }

                SEditableTriangle tri;
                tri.m_A = vRemap[ia];
                tri.m_B = vRemap[ib];
                tri.m_C = vRemap[ic];

                if (tri.m_A == tri.m_B || tri.m_B == tri.m_C || tri.m_A == tri.m_C)
                {
                    continue;
                }

                pMesh->m_EditableMesh.m_vTriangles.push_back(tri);
            }

            if (edit.m_vSelectedVertices.empty() && !pMesh->m_EditableMesh.m_vVertices.empty())
            {
                edit.m_vSelectedVertices.push_back(0);
            }
        }
    }

    if (pMesh->m_VertexGizmo)
    {
        ImGui::Text(lang.Word("vertices"), (int)pMesh->m_EditableMesh.m_vVertices.size());
        ImGui::Text("%s: %d", lang.Word("triangles"), (int)pMesh->m_EditableMesh.m_vTriangles.size());

        const std::vector<int> vStrayVertices = FindStrayEditableVertices(pMesh->m_EditableMesh);
        if (!vStrayVertices.empty())
        {
            ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.2f, 1.0f), lang.Word("stray_vertices"), (int)vStrayVertices.size());
            if (ImGui::Button(lang.Word("select_stray_vertex")))
            {
                edit.m_vSelectedVertices.assign(1, vStrayVertices.front());
            }
        }

        if (!pMesh->m_AssetName.empty() && ImGui::Button(lang.Word("reset_editable_mesh")))
        {
            editor.SaveState();
            pMesh->m_EditableMesh = {};
            pMesh->m_IsEditableMesh = false;
            pMesh->m_VertexGizmo = false;
            edit.m_vSelectedVertices.clear();
            quark::CSceneRuntime::RestoreEntityModel(entity, editor.m_Assets);
            CEntityTextureService::MarkEntityBoundsDirty(&entity);
            CEntityTextureService::MarkEntityUVDirty(&entity);
            return;
        }

        if (!edit.m_vSelectedVertices.empty() && edit.m_vSelectedVertices[0] >= 0 &&
            edit.m_vSelectedVertices[0] < (int)pMesh->m_EditableMesh.m_vVertices.size())
        {
            SEditableVertex& selectedVertex = pMesh->m_EditableMesh.m_vVertices[edit.m_vSelectedVertices[0]];
            const Mat4 meshWorld = quark::ComposeMeshWorld(editor.m_Scene, entity);
            const Vec3 worldPosition = Vec3Transform(selectedVertex.m_Position, meshWorld);
            float aVertexPos[3] = { worldPosition.x, worldPosition.y, worldPosition.z };

            ImGui::Separator();

            const bool changed = ImGui::DragFloat3("##vertex_position", aVertexPos, 0.1f);
            if (ImGui::IsItemActivated() || !ImGui::IsItemActive())
            {
                edit.m_InspectorDragSaved = false;
            }
            const Vec3 requestedWorld(aVertexPos[0], aVertexPos[1], aVertexPos[2]);
            const Vec3 requestedLocal = Vec3Transform(requestedWorld, meshWorld.inverted());
            const bool reachable = (Vec3Transform(requestedLocal, meshWorld) - requestedWorld).length() <=
                0.001f * std::max(1.0f, requestedWorld.length());
            if (changed && reachable)
            {
                if (!edit.m_InspectorDragSaved)
                {
                    editor.SaveState();
                    edit.m_InspectorDragSaved = true;
                }

                selectedVertex.m_Position = requestedLocal;

                RebuildMeshFromEditable(pMesh->m_Model, pMesh->m_EditableMesh);

                CEntityTextureService::MarkEntityBoundsDirty(&entity);
                CEntityTextureService::MarkEntityUVDirty(&entity);
            }

            ImGui::Text("%s", lang.Word("vertex_position"));
        }
    }
}

void CComponentUIHelper::DrawMaterialComponent(CEditor& editor, CEntity& entity, CMaterialComponent* pMaterial)
{
    if (!pMaterial)
    {
        return;
    }

    ImGui::Text("%s", lang.Word("material_properties"));
    ImGui::Spacing();

    CMaterialComponent* pMat = entity.GetMaterialComponent();
    CMeshComponent* pMesh = entity.GetMeshComponent();
    if (!pMat || !pMesh)
    {
        return;
    }

    ImGui::Text(lang.Word("material_slots_n"), pMesh->m_Model.materialCount);
    for (int slot = 0; slot < pMesh->m_Model.materialCount; ++slot)
    {
        const int materialIndex = slot;
        if (materialIndex < 0 || materialIndex >= pMesh->m_Model.materialCount || !pMesh->m_Model.materials)
        {
            continue;
        }

        const Material& material = pMesh->m_Model.materials[materialIndex];
        const bool hasAlbedo = material.maps && material.maps[MATERIAL_MAP_ALBEDO].texture.valid;
        const bool hasNormal = material.maps && material.maps[MATERIAL_MAP_NORMAL].texture.valid;
        const bool hasRoughness = material.maps && material.maps[MATERIAL_MAP_ROUGHNESS].texture.valid;
        const bool hasMetallic = material.maps && material.maps[MATERIAL_MAP_METALNESS].texture.valid;
        ImGui::Text(lang.Word("slot_n_albedo_n_normal_n_roughness_n_met"), slot, hasAlbedo ? "yes" : "no",
                    hasNormal ? "yes" : "no", hasRoughness ? "yes" : "no", hasMetallic ? "yes" : "no");
    }

    SMaterialPickerState& picker = editor.m_Ui.m_MaterialPicker;

    if (picker.m_NeedsUpdate)
    {
        picker.m_vMaterialPaths = GetAllMaterialsInProject(editor.m_ProjectPath);
        picker.m_vMaterialPaths.insert(picker.m_vMaterialPaths.begin(), "None");
        picker.m_vDisplayNames.clear();
        picker.m_vMaterialNames.clear();

        for (const auto& matPath : picker.m_vMaterialPaths)
        {
            picker.m_vDisplayNames.push_back(
                matPath == "None" ? "None" : std::filesystem::path(matPath).filename().generic_string());
        }
        for (const auto& displayName : picker.m_vDisplayNames)
        {
            picker.m_vMaterialNames.push_back(displayName.c_str());
        }

        picker.m_NeedsUpdate = false;
    }

    if (pMesh->m_Model.materialCount > 0)
    {
        pMat->m_vMaterialSlotSources.resize(pMesh->m_Model.materialCount);
        ImGui::Separator();
        ImGui::Text("%s", lang.Word("material_assignment_by_slot"));
        for (int slot = 0; slot < pMesh->m_Model.materialCount; ++slot)
        {
            int slotMaterialIndex = 0;
            for (int i = 1; i < static_cast<int>(picker.m_vMaterialPaths.size()); ++i)
            {
                if (picker.m_vMaterialPaths[i] == pMat->m_vMaterialSlotSources[slot])
                {
                    slotMaterialIndex = i;
                    break;
                }
            }

            ImGui::PushID(slot);
            ImGui::Text(lang.Word("slot_n"), slot);
            ImGui::SameLine();
            if (ImGui::Combo("##slot_material", &slotMaterialIndex, picker.m_vMaterialNames.data(),
                             static_cast<int>(picker.m_vMaterialNames.size())))
            {
                editor.SaveState();
                if (slotMaterialIndex == 0)
                {
                    if (pMesh->m_Model.materials && pMesh->m_Model.materials[slot].maps)
                    {
                        pMesh->m_Model.materials[slot].maps[MATERIAL_MAP_ALBEDO].texture = { 0 };
                        pMesh->m_Model.materials[slot].maps[MATERIAL_MAP_NORMAL].texture = { 0 };
                        pMesh->m_Model.materials[slot].maps[MATERIAL_MAP_ROUGHNESS].texture = { 0 };
                        pMesh->m_Model.materials[slot].maps[MATERIAL_MAP_METALNESS].texture = { 0 };
                    }
                    pMat->m_vMaterialSlotSources[slot].clear();
                }
                else if (slotMaterialIndex < static_cast<int>(picker.m_vMaterialPaths.size()))
                {
                    LoadMaterialToEntity(&entity, picker.m_vMaterialPaths[slotMaterialIndex], slot);
                    pMat->m_vMaterialSlotSources[slot] = picker.m_vMaterialPaths[slotMaterialIndex];
                }
            }
            if (editor.m_Ui.m_Layout.m_SceneAssetDragging &&
                ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
            {
                const std::filesystem::path draggedPath = !editor.m_Ui.m_Layout.m_DraggedSceneAssetPath.empty()
                    ? std::filesystem::path(editor.m_Ui.m_Layout.m_DraggedSceneAssetPath)
                    : std::filesystem::path(editor.m_Ui.m_Layout.m_DraggedSceneAssetName);
                if (CSceneAssetDrop::IsMaterialExtension(draggedPath))
                {
                    ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                        IM_COL32(80, 180, 255, 255), 3.0f, 2.0f);
                    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
                    {
                        CSceneAssetDrop::ApplyMaterialToEntity(editor, entity, draggedPath, slot);
                        editor.m_Ui.m_Layout.m_SceneAssetDragging = false;
                        editor.m_Ui.m_Layout.m_DraggedSceneAssetName.clear();
                        editor.m_Ui.m_Layout.m_DraggedSceneAssetPath.clear();
                    }
                }
            }
            ImGui::PopID();
        }
    }

    picker.m_SelectedIndex = 0;
    if (!pMat->m_TextureName.empty())
    {
        const std::filesystem::path currentPath = std::filesystem::current_path();
        std::filesystem::path materialPath(pMat->m_TextureName);
        if (materialPath.is_absolute())
        {
            std::error_code relativeError;
            materialPath = std::filesystem::relative(materialPath, currentPath, relativeError);
            if (relativeError)
            {
                materialPath = std::filesystem::path(pMat->m_TextureName).filename();
            }
        }

        const std::string displayPath = materialPath.generic_string();
        for (int i = 1; i < static_cast<int>(picker.m_vMaterialPaths.size()); ++i)
        {
            if (picker.m_vMaterialPaths[i] == displayPath)
            {
                picker.m_SelectedIndex = i;
                break;
            }
        }
    }

    ImGui::Text("%s", lang.Word("material_file"));
    if (!picker.m_vMaterialNames.empty())
    {
        if (ImGui::Combo("##material_combo", &picker.m_SelectedIndex, picker.m_vMaterialNames.data(),
                         static_cast<int>(picker.m_vMaterialNames.size())))
        {
            editor.SaveState();
            if (picker.m_SelectedIndex == 0)
            {
                CEntityTextureService::ClearMaterialTextures(&entity);
                pMat->m_TextureName.clear();
                pMat->m_Texture = { 0 };
                pMat->m_TextureSource = TEXTURE_NONE;
            }
            else if (picker.m_SelectedIndex > 0 &&
                     picker.m_SelectedIndex < static_cast<int>(picker.m_vMaterialPaths.size()))
            {
                const std::string& selectedPath = picker.m_vMaterialPaths[picker.m_SelectedIndex];
                if (std::filesystem::exists(selectedPath))
                {
                    LoadMaterialToEntity(&entity, selectedPath);
                }
            }
        }
    }
    else
    {
        ImGui::Text("%s", lang.Word("no_materials_found"));
    }

    std::vector<const char*> vTextureNames;
    vTextureNames.reserve(editor.m_Assets.TextureCount());
    editor.m_Ui.m_Inspector.m_SelectedTextureIndex = 0;
    for (size_t i = 0; i < editor.m_Assets.TextureCount(); ++i)
    {
        vTextureNames.push_back(editor.m_Assets.TextureByIndex(i).m_Name.c_str());
        if (editor.m_Assets.TextureByIndex(i).m_Name == pMat->m_AlbedoTextureName)
        {
            editor.m_Ui.m_Inspector.m_SelectedTextureIndex = static_cast<int>(i);
        }
    }

    ImGui::Text("%s", lang.Word("direct_texture"));
    if (!vTextureNames.empty() &&
        ImGui::Combo("##direct_texture", &editor.m_Ui.m_Inspector.m_SelectedTextureIndex, vTextureNames.data(),
                     static_cast<int>(vTextureNames.size())))
    {
        editor.SaveState();
        const int selectedTextureIndex = editor.m_Ui.m_Inspector.m_SelectedTextureIndex;
        if (selectedTextureIndex == 0)
        {
            pMat->m_AlbedoTextureName.clear();
            pMat->m_Texture = { 0 };
            if (pMat->m_TextureName.empty())
            {
                pMat->m_TextureSource = TEXTURE_NONE;
                CEntityTextureService::ClearMaterialTextures(&entity);
            }
            else if (std::filesystem::exists(pMat->m_TextureName))
            {
                LoadMaterialToEntity(&entity, pMat->m_TextureName);
            }
        }
        else
        {
            pMat->m_AlbedoTextureName = editor.m_Assets.TextureByIndex(selectedTextureIndex).m_Name;
            pMat->m_TextureName.clear();
            pMat->m_Texture = editor.m_Assets.AcquireTexture(static_cast<size_t>(selectedTextureIndex));
            pMat->m_TextureSource = TEXTURE_EXTERNAL;
        }
        CEntityTextureService::MarkEntityUVDirty(&entity);
    }

    editor.m_Ui.m_Inspector.m_SelectedNormalIndex = 0;
    for (size_t i = 0; i < editor.m_Assets.TextureCount(); ++i)
    {
        if (editor.m_Assets.TextureByIndex(i).m_Name == pMat->m_NormalTextureName)
        {
            editor.m_Ui.m_Inspector.m_SelectedNormalIndex = static_cast<int>(i);
            break;
        }
    }
    ImGui::Text("%s", lang.Word("normal_map"));
    if (!vTextureNames.empty() &&
        ImGui::Combo("##normal_map", &editor.m_Ui.m_Inspector.m_SelectedNormalIndex, vTextureNames.data(),
                     static_cast<int>(vTextureNames.size())))
    {
        editor.SaveState();
        const int selectedNormalIndex = editor.m_Ui.m_Inspector.m_SelectedNormalIndex;
        if (selectedNormalIndex == 0)
        {
            pMat->m_NormalTextureName.clear();
            for (int m = 0; m < pMesh->m_Model.materialCount; ++m)
            {
                if (pMesh->m_Model.materials[m].maps)
                {
                    pMesh->m_Model.materials[m].maps[MATERIAL_MAP_NORMAL].texture = { 0 };
                }
            }
        }
        else
        {
            pMat->m_NormalTextureName = editor.m_Assets.TextureByIndex(selectedNormalIndex).m_Name;
            const Texture2D normalTexture = editor.m_Assets.AcquireTexture(static_cast<size_t>(selectedNormalIndex));
            for (int m = 0; m < pMesh->m_Model.materialCount; ++m)
            {
                if (pMesh->m_Model.materials[m].maps)
                {
                    pMesh->m_Model.materials[m].maps[MATERIAL_MAP_NORMAL].texture = normalTexture;
                }
            }
        }
    }
    if (editor.m_Ui.m_Layout.m_SceneAssetDragging &&
        ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
    {
        const std::filesystem::path draggedPath = !editor.m_Ui.m_Layout.m_DraggedSceneAssetPath.empty()
            ? std::filesystem::path(editor.m_Ui.m_Layout.m_DraggedSceneAssetPath)
            : std::filesystem::path(editor.m_Ui.m_Layout.m_DraggedSceneAssetName);
        if (CSceneAssetDrop::IsTextureExtension(draggedPath))
        {
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                IM_COL32(80, 180, 255, 255), 3.0f, 2.0f);
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                CSceneAssetDrop::ApplyTextureToEntitySlot(editor, entity, draggedPath,
                                                          CSceneAssetDrop::ETextureDropSlot::NORMAL);
                editor.m_Ui.m_Layout.m_SceneAssetDragging = false;
                editor.m_Ui.m_Layout.m_DraggedSceneAssetName.clear();
                editor.m_Ui.m_Layout.m_DraggedSceneAssetPath.clear();
            }
        }
    }

    auto drawPbrTextureSlot = [&](const char* pLabel, const char* pComboId, std::string& textureName, int mapIndex,
                                  CSceneAssetDrop::ETextureDropSlot dropSlot)
    {
        int selectedIndex = 0;
        for (size_t i = 0; i < editor.m_Assets.TextureCount(); ++i)
        {
            if (editor.m_Assets.TextureByIndex(i).m_Name == textureName)
            {
                selectedIndex = static_cast<int>(i);
                break;
            }
        }
        ImGui::Text("%s", pLabel);
        if (!vTextureNames.empty() &&
            ImGui::Combo(pComboId, &selectedIndex, vTextureNames.data(), static_cast<int>(vTextureNames.size())))
        {
            editor.SaveState();
            if (selectedIndex == 0)
            {
                textureName.clear();
                for (int m = 0; m < pMesh->m_Model.materialCount; ++m)
                {
                    if (pMesh->m_Model.materials[m].maps)
                    {
                        pMesh->m_Model.materials[m].maps[mapIndex].texture = { 0 };
                    }
                }
            }
            else
            {
                textureName = editor.m_Assets.TextureByIndex(selectedIndex).m_Name;
                const Texture2D mapTexture = editor.m_Assets.AcquireTexture(static_cast<size_t>(selectedIndex));
                for (int m = 0; m < pMesh->m_Model.materialCount; ++m)
                {
                    if (pMesh->m_Model.materials[m].maps)
                    {
                        pMesh->m_Model.materials[m].maps[mapIndex].texture = mapTexture;
                    }
                }
            }
            editor.m_SceneDirty = true;
            editor.RequestSceneRedraw();
        }
        if (editor.m_Ui.m_Layout.m_SceneAssetDragging &&
            ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
        {
            const std::filesystem::path draggedPath = !editor.m_Ui.m_Layout.m_DraggedSceneAssetPath.empty()
                ? std::filesystem::path(editor.m_Ui.m_Layout.m_DraggedSceneAssetPath)
                : std::filesystem::path(editor.m_Ui.m_Layout.m_DraggedSceneAssetName);
            if (CSceneAssetDrop::IsTextureExtension(draggedPath))
            {
                ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                    IM_COL32(80, 180, 255, 255), 3.0f, 2.0f);
                if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
                {
                    CSceneAssetDrop::ApplyTextureToEntitySlot(editor, entity, draggedPath, dropSlot);
                    editor.m_Ui.m_Layout.m_SceneAssetDragging = false;
                    editor.m_Ui.m_Layout.m_DraggedSceneAssetName.clear();
                    editor.m_Ui.m_Layout.m_DraggedSceneAssetPath.clear();
                }
            }
        }
    };

    drawPbrTextureSlot(lang.Word("roughness_map"), "##roughness_map", pMat->m_RoughnessTextureName,
                       MATERIAL_MAP_ROUGHNESS, CSceneAssetDrop::ETextureDropSlot::ROUGHNESS);
    drawPbrTextureSlot(lang.Word("metallic_map"), "##metallic_map", pMat->m_MetallicTextureName, MATERIAL_MAP_METALNESS,
                       CSceneAssetDrop::ETextureDropSlot::METALLIC);

    if (!pMat->m_TextureName.empty() && pMat->m_TextureName.length() > 4 &&
        pMat->m_TextureName.substr(pMat->m_TextureName.length() - 4) == ".mtl")
    {
        ImGui::TextDisabled("%s: %s", lang.Word("current"), pMat->m_TextureName.c_str());
    }
    else
    {
        ImGui::TextDisabled("%s: %s", lang.Word("current"), lang.Word("none"));
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Text("%s", lang.Word("uv_settings"));
    ImGui::Spacing();

    bool uvChanged = false;

    const auto trackMaterialEdit = [&]()
    {
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
    };

    bool textureStretch = pMat->m_TextureStretch;
    if (ImGui::Checkbox(lang.Word("stretch_texture"), &textureStretch))
    {
        trackMaterialEdit();
        pMat->m_TextureStretch = textureStretch;
        uvChanged = true;
    }

    if (!pMat->m_TextureStretch)
    {
        if (ImGui::DragFloat(lang.Word("repeat_u"), &pMat->m_TextureRepeatU, 0.1f, 0.1f, 10.0f))
        {
            trackMaterialEdit();
            uvChanged = true;
        }

        if (ImGui::DragFloat(lang.Word("repeat_v"), &pMat->m_TextureRepeatV, 0.1f, 0.1f, 10.0f))
        {
            trackMaterialEdit();
            uvChanged = true;
        }

        float aUvScale[2] = { pMat->m_UvScale.x, pMat->m_UvScale.y };
        if (ImGui::DragFloat2(lang.Word("uv_scale_x"), aUvScale, 0.1f, 0.1f, 5.0f))
        {
            trackMaterialEdit();
            pMat->m_UvScale = { aUvScale[0], aUvScale[1] };
            uvChanged = true;
        }
    }

    bool autoUv = pMat->m_AutoUv;
    if (ImGui::Checkbox(lang.Word("auto_uv"), &autoUv))
    {
        trackMaterialEdit();
        pMat->m_AutoUv = autoUv;
        if (autoUv)
        {
            pMat->m_TextureStretch = false;
        }
        uvChanged = true;
    }

    const CTransformComponent* pUvTransform = entity.GetTransformComponent();
    if (pMat->m_TextureStretch && pUvTransform && CEntityTextureService::IsStretchedScale(pUvTransform->m_Scale))
    {
        ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.2f, 1.0f), "%s", lang.Word("stretched_texture_hint"));
        if (ImGui::Button(lang.Word("use_world_uv")))
        {
            editor.SaveState();
            CEntityTextureService::EnableWorldUv(&entity);
            uvChanged = true;
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextUnformatted(lang.Word("pbr_surface"));

    if (ImGui::SliderFloat(lang.Word("metallic"), &pMat->m_Metallic, 0.0f, 1.0f, "%.2f"))
    {
        trackMaterialEdit();
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
    }
    if (ImGui::SliderFloat(lang.Word("roughness"), &pMat->m_Roughness, 0.04f, 1.0f, "%.2f"))
    {
        trackMaterialEdit();
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
    }

    float aEmissionColor[3] = { static_cast<float>(pMat->m_EmissionColor.r) / 255.0f,
                                static_cast<float>(pMat->m_EmissionColor.g) / 255.0f,
                                static_cast<float>(pMat->m_EmissionColor.b) / 255.0f };
    if (ImGui::ColorEdit3(lang.Word("emission_color"), aEmissionColor))
    {
        trackMaterialEdit();
        pMat->m_EmissionColor = { static_cast<unsigned char>(std::clamp(aEmissionColor[0], 0.0f, 1.0f) * 255.0f),
                                  static_cast<unsigned char>(std::clamp(aEmissionColor[1], 0.0f, 1.0f) * 255.0f),
                                  static_cast<unsigned char>(std::clamp(aEmissionColor[2], 0.0f, 1.0f) * 255.0f), 255 };
        if (pMat->m_EmissionIntensity <= 0.0f &&
            (pMat->m_EmissionColor.r > 0 || pMat->m_EmissionColor.g > 0 || pMat->m_EmissionColor.b > 0))
        {
            pMat->m_EmissionIntensity = 1.0f;
        }
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
    }
    if (ImGui::SliderFloat(lang.Word("emission_intensity"), &pMat->m_EmissionIntensity, 0.0f, 10.0f, "%.2f"))
    {
        trackMaterialEdit();
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
    }

    if (uvChanged)
    {
        CEntityTextureService::MarkEntityUVDirty(&entity);
    }
}

void CComponentUIHelper::DrawLightComponent(CEditor& editor, CEntity& entity, CLightComponent* pLight, Shader shader)
{
    if (!pLight)
    {
        return;
    }

    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        editor.SaveState();
    }

    ImGui::Text("%s", lang.Word("light_properties"));
    ImGui::Spacing();

    bool changed = false;

    CTransformComponent* pTransform = entity.GetTransformComponent();
    float aLightPosition[3] = { pTransform ? pTransform->m_Position.x : pLight->m_Light.m_Position.x,
                                pTransform ? pTransform->m_Position.y : pLight->m_Light.m_Position.y,
                                pTransform ? pTransform->m_Position.z : pLight->m_Light.m_Position.z };
    if (ImGui::DragFloat3(lang.Word("position"), aLightPosition, 0.1f))
    {
        if (pTransform)
        {
            pTransform->ClearLocalMatrixOverride();
            pTransform->m_Position = Vec3(aLightPosition[0], aLightPosition[1], aLightPosition[2]);
            CEntityTextureService::MarkEntityBoundsDirty(&entity);
        }
        pLight->m_Light.m_Position = Vec3(aLightPosition[0], aLightPosition[1], aLightPosition[2]);
        changed = true;
    }
    changed |= ImGui::DragFloat3(lang.Word("target"), (float*)&pLight->m_Light.m_Target, 0.1f);

    float aLightColor[4] = { pLight->m_Light.m_Color.r / 255.0f, pLight->m_Light.m_Color.g / 255.0f,
                             pLight->m_Light.m_Color.b / 255.0f, pLight->m_Light.m_Color.a / 255.0f };
    if (ImGui::ColorEdit4(lang.Word("color"), aLightColor))
    {
        pLight->m_Light.m_Color = { static_cast<unsigned char>(aLightColor[0] * 255.0f),
                                    static_cast<unsigned char>(aLightColor[1] * 255.0f),
                                    static_cast<unsigned char>(aLightColor[2] * 255.0f),
                                    static_cast<unsigned char>(aLightColor[3] * 255.0f) };
        changed = true;
    }

    changed |= ImGui::DragFloat(lang.Word("intensity"), &pLight->m_Light.m_Intensity, 0.1f, 0.0f, 10.0f);
    changed |= ImGui::DragFloat(lang.Word("range"), &pLight->m_Light.m_Range, 0.1f, 0.1f, 100.0f);
    changed |= ImGui::DragFloat(lang.Word("spot_angle"), &pLight->m_Light.m_SpotAngle, 1.0f, 5.0f, 180.0f);

    const char* apLightTypes[] = { lang.Word("directional"), lang.Word("point"), lang.Word("spot") };

    const int aLightTypeValues[] = { LIGHT_TYPE_DIRECTIONAL, LIGHT_TYPE_POINT, LIGHT_TYPE_SPOT };

    int lightTypeIndex = 0;
    for (int i = 0; i < IM_ARRAYSIZE(aLightTypeValues); i++)
    {
        if (pLight->m_Light.m_Light.type == aLightTypeValues[i])
        {
            lightTypeIndex = i;
            break;
        }
    }

    if (ImGui::Combo(lang.Word("light_type"), &lightTypeIndex, apLightTypes, IM_ARRAYSIZE(apLightTypes)))
    {
        pLight->m_Light.m_Light.type = aLightTypeValues[lightTypeIndex];
        changed = true;
    }

    if (pLight->m_Enabled != pLight->m_Light.m_Enabled)
    {
        changed = true;
    }

    if (changed)
    {
        if (pTransform)
        {
            pLight->m_Light.m_Position = pTransform->m_Position;
        }
        pLight->m_Light.m_Enabled = pLight->m_Enabled;

        if (pLight->m_Light.m_Id != -1)
        {
            UpdateLighting(shader, pLight->m_Light);
        }
    }
}

void CComponentUIHelper::DrawCollisionComponent(CEditor& editor, CEntity& entity, CCollisionComponent* pCollision)
{
    if (!pCollision)
    {
        return;
    }

    bool changed = false;

    const auto beginColliderTable = [](const char* pTableId) -> bool
    {
        if (!ImGui::BeginTable(pTableId, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoBordersInBody))
        {
            return false;
        }
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch, 0.42f);
        ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch, 0.58f);
        return true;
    };

    const auto drawRowLabel = [](const char* pLabel, float indent = 0.0f)
    {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (indent > 0.0f)
        {
            ImGui::Indent(indent);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(pLabel);
        if (indent > 0.0f)
        {
            ImGui::Unindent(indent);
        }
        ImGui::TableNextColumn();
    };

    const auto drawVec3Field = [&](const char* pIdPrefix, Vec3& vec, float speed, float minVal, float maxVal) -> bool
    {
        const float avail = ImGui::GetContentRegionAvail().x;
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float labelW = ImGui::CalcTextSize("X").x + spacing;
        const float fieldW = std::max(28.0f, (avail - labelW * 3.0f - spacing * 2.0f) / 3.0f);

        bool modified = false;

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("X");
        ImGui::SameLine(0.0f, spacing);
        ImGui::SetNextItemWidth(fieldW);
        if (ImGui::DragFloat((std::string("##") + pIdPrefix + "_X").c_str(), &vec.x, speed, minVal, maxVal, "%g"))
        {
            modified = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        ImGui::SameLine(0.0f, spacing);
        ImGui::TextUnformatted("Y");
        ImGui::SameLine(0.0f, spacing);
        ImGui::SetNextItemWidth(fieldW);
        if (ImGui::DragFloat((std::string("##") + pIdPrefix + "_Y").c_str(), &vec.y, speed, minVal, maxVal, "%g"))
        {
            modified = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        ImGui::SameLine(0.0f, spacing);
        ImGui::TextUnformatted("Z");
        ImGui::SameLine(0.0f, spacing);
        ImGui::SetNextItemWidth(fieldW);
        if (ImGui::DragFloat((std::string("##") + pIdPrefix + "_Z").c_str(), &vec.z, speed, minVal, maxVal, "%g"))
        {
            modified = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        return modified;
    };

    const auto drawMaterialRow = [&]()
    {
        drawRowLabel(lang.Word("material"));
        ImGui::SetNextItemWidth(-FLT_MIN);
        const char* apMaterialPresets[] = { lang.Word("none_physic_material"),
                                            lang.Word("default"),
                                            lang.Word("bouncy"),
                                            lang.Word("ice"),
                                            lang.Word("rubber"),
                                            lang.Word("metal") };
        int preset = static_cast<int>(pCollision->m_MaterialPreset);
        if (ImGui::Combo("##ColMaterial", &preset, apMaterialPresets, IM_ARRAYSIZE(apMaterialPresets)))
        {
            editor.SaveState();
            pCollision->m_MaterialPreset = static_cast<EPhysicMaterialPreset>(preset);
            changed = true;
        }
    };

    if (beginColliderTable("##ColliderHeaderTable"))
    {
        drawRowLabel(lang.Word("type"));
        ImGui::SetNextItemWidth(-FLT_MIN);
        const char* apColliderTypes[] = { lang.Word("box_collider"), lang.Word("sphere_collider"),
                                          lang.Word("capsule_collider"), lang.Word("mesh_collider") };
        int colliderType = static_cast<int>(pCollision->m_ColliderType);
        if (ImGui::Combo("##ColType", &colliderType, apColliderTypes, IM_ARRAYSIZE(apColliderTypes)))
        {
            editor.SaveState();
            pCollision->m_ColliderType = static_cast<EColliderType>(colliderType);
            pCollision->m_Dirty = true;
            changed = true;
        }

        drawRowLabel(lang.Word("visualize"));
        if (ImGui::Checkbox("##ColVisualize", &pCollision->m_Visualize))
        {
            editor.SaveState();
            changed = true;
        }

        switch (pCollision->m_ColliderType)
        {
            case COLLIDER_BOX:
            {
                drawRowLabel(lang.Word("is_trigger"));
                if (ImGui::Checkbox("##ColIsTrigger", &pCollision->m_IsTrigger))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawRowLabel(lang.Word("provides_contacts"));
                if (ImGui::Checkbox("##ColProvidesContacts", &pCollision->m_ProvidesContacts))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawMaterialRow();

                drawRowLabel(lang.Word("center"));
                if (drawVec3Field("ColBoxCenter", pCollision->m_Center, 0.05f, -10000.0f, 10000.0f))
                {
                    pCollision->m_Dirty = true;
                    changed = true;
                }

                drawRowLabel(lang.Word("size"));
                if (drawVec3Field("ColBoxSize", pCollision->m_Size, 0.05f, 0.001f, 10000.0f))
                {
                    pCollision->m_Size.x = std::max(0.001f, pCollision->m_Size.x);
                    pCollision->m_Size.y = std::max(0.001f, pCollision->m_Size.y);
                    pCollision->m_Size.z = std::max(0.001f, pCollision->m_Size.z);
                    pCollision->m_Dirty = true;
                    changed = true;
                }
                break;
            }

            case COLLIDER_SPHERE:
            {
                drawRowLabel(lang.Word("is_trigger"));
                if (ImGui::Checkbox("##ColIsTrigger", &pCollision->m_IsTrigger))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawRowLabel(lang.Word("provides_contacts"));
                if (ImGui::Checkbox("##ColProvidesContacts", &pCollision->m_ProvidesContacts))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawMaterialRow();

                drawRowLabel(lang.Word("center"));
                if (drawVec3Field("ColSphereCenter", pCollision->m_Center, 0.05f, -10000.0f, 10000.0f))
                {
                    pCollision->m_Dirty = true;
                    changed = true;
                }

                drawRowLabel(lang.Word("radius"));
                ImGui::SetNextItemWidth(-FLT_MIN);
                float radius = pCollision->m_Radius;
                if (ImGui::DragFloat("##ColSphereRadius", &radius, 0.02f, 0.001f, 10000.0f, "%g"))
                {
                    pCollision->m_Radius = std::max(0.001f, radius);
                    pCollision->m_Dirty = true;
                    changed = true;
                }
                if (ImGui::IsItemActivated())
                {
                    editor.SaveState();
                }
                break;
            }

            case COLLIDER_CAPSULE:
            {
                drawRowLabel(lang.Word("is_trigger"));
                if (ImGui::Checkbox("##ColIsTrigger", &pCollision->m_IsTrigger))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawRowLabel(lang.Word("provides_contacts"));
                if (ImGui::Checkbox("##ColProvidesContacts", &pCollision->m_ProvidesContacts))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawMaterialRow();

                drawRowLabel(lang.Word("center"));
                if (drawVec3Field("ColCapCenter", pCollision->m_Center, 0.05f, -10000.0f, 10000.0f))
                {
                    pCollision->m_Dirty = true;
                    changed = true;
                }

                drawRowLabel(lang.Word("radius"));
                ImGui::SetNextItemWidth(-FLT_MIN);
                float radius = pCollision->m_Radius;
                if (ImGui::DragFloat("##ColCapRadius", &radius, 0.02f, 0.001f, 10000.0f, "%g"))
                {
                    pCollision->m_Radius = std::max(0.001f, radius);
                    pCollision->m_Dirty = true;
                    changed = true;
                }
                if (ImGui::IsItemActivated())
                {
                    editor.SaveState();
                }

                drawRowLabel(lang.Word("height"));
                ImGui::SetNextItemWidth(-FLT_MIN);
                float height = pCollision->m_Height;
                if (ImGui::DragFloat("##ColCapHeight", &height, 0.05f, 0.01f, 10000.0f, "%g"))
                {
                    pCollision->m_Height = std::max(0.01f, height);
                    pCollision->m_Dirty = true;
                    changed = true;
                }
                if (ImGui::IsItemActivated())
                {
                    editor.SaveState();
                }

                drawRowLabel(lang.Word("direction"));
                ImGui::SetNextItemWidth(-FLT_MIN);
                const char* apDirections[] = { lang.Word("x_axis"), lang.Word("y_axis"), lang.Word("z_axis") };
                int direction = static_cast<int>(pCollision->m_Direction);
                if (ImGui::Combo("##ColCapDir", &direction, apDirections, IM_ARRAYSIZE(apDirections)))
                {
                    editor.SaveState();
                    pCollision->m_Direction = static_cast<ECapsuleDirection>(direction);
                    pCollision->m_Dirty = true;
                    changed = true;
                }
                break;
            }

            case COLLIDER_MESH:
            {
                drawRowLabel(lang.Word("convex"));
                if (ImGui::Checkbox("##ColMeshConvex", &pCollision->m_Convex))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawRowLabel(lang.Word("is_trigger"));
                if (ImGui::Checkbox("##ColIsTrigger", &pCollision->m_IsTrigger))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawRowLabel(lang.Word("provides_contacts"));
                if (ImGui::Checkbox("##ColProvidesContacts", &pCollision->m_ProvidesContacts))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawMaterialRow();

                drawRowLabel(lang.Word("mesh"));
                const CMeshComponent* pMeshComp = entity.GetMeshComponent();
                std::string meshLabel = lang.Word("none_mesh");
                if (pMeshComp)
                {
                    meshLabel =
                        pMeshComp->m_AssetName.empty() ? ObjectTypeName(pMeshComp->m_Type) : pMeshComp->m_AssetName;
                }
                ImGui::BeginDisabled(true);
                ImGui::SetNextItemWidth(-FLT_MIN);
                char aMeshBuf[256] = {};
                std::snprintf(aMeshBuf, sizeof(aMeshBuf), "%s", meshLabel.c_str());
                ImGui::InputText("##ColMeshRef", aMeshBuf, sizeof(aMeshBuf), ImGuiInputTextFlags_ReadOnly);
                ImGui::EndDisabled();
                break;
            }
        }

        ImGui::EndTable();
    }

    if (changed)
    {
        editor.m_SceneDirty = true;
        CEntityTextureService::MarkEntityBoundsDirty(&entity);
    }
}

void CComponentUIHelper::Draw3dTextComponent(CEditor& editor, CEntity& entity, CText3DComponent* pText)
{
    if (!pText)
    {
        return;
    }

    char aBuf[256] = {};
    std::snprintf(aBuf, sizeof(aBuf), "%s", pText->m_Text.c_str());

    if (ImGui::InputText(lang.Word("text"), aBuf, sizeof(aBuf), ImGuiInputTextFlags_EnterReturnsTrue))
    {
        editor.SaveState();
        pText->m_Text = aBuf;
        CModelService::UpdateModel(&entity, editor.m_Text);
        CEntityTextureService::MarkEntityBoundsDirty(&entity);
    }

    auto drag = [&](const char* pLabel, float& val, float spd, float mn, float mx)
    {
        if (ImGui::DragFloat(pLabel, &val, spd, mn, mx))
        {
            editor.SaveState();
            CModelService::UpdateModel(&entity, editor.m_Text);
            CEntityTextureService::MarkEntityBoundsDirty(&entity);
        }
    };

    drag(lang.Word("size"), pText->m_Size, 0.01f, 0.05f, 10.f);
    drag(lang.Word("thickness"), pText->m_Thickness, 0.01f, 0.01f, 5.f);
    drag(lang.Word("letter_spacing"), pText->m_LetterSpacing, 0.005f, 0.f, 100);

    ImGui::Separator();

    SFontPickerState& fonts = editor.m_Ui.m_FontPicker;

    auto rebuildFontNamePtrs = [&fonts]()
    {
        fonts.m_vFontNames.clear();
        fonts.m_vFontNames.reserve(fonts.m_vFonts.size());
        for (const auto& f : fonts.m_vFonts)
        {
            fonts.m_vFontNames.push_back(f.first.c_str());
        }
    };

    if (!fonts.m_Scanned)
    {
        fonts.m_vFonts = CFreetypeTextMesh::GetSystemFonts();
        rebuildFontNamePtrs();
        fonts.m_Scanned = true;
    }

    if (!pText->m_FontPath.empty())
    {
        bool foundPath = false;
        for (size_t i = 0; i < fonts.m_vFonts.size(); ++i)
        {
            if (fonts.m_vFonts[i].second == pText->m_FontPath)
            {
                fonts.m_SelectedIndex = static_cast<int>(i);
                foundPath = true;
                break;
            }
        }
        if (!foundPath)
        {
            const std::string customName = std::filesystem::path(pText->m_FontPath).stem().string();
            fonts.m_vFonts.emplace_back(customName.empty() ? pText->m_FontPath : customName, pText->m_FontPath);
            rebuildFontNamePtrs();
            fonts.m_SelectedIndex = static_cast<int>(fonts.m_vFonts.size()) - 1;
        }
    }

    ImGui::Text("%s", lang.Word("font"));
    if (!fonts.m_vFontNames.empty())
    {
        if (ImGui::Combo("##font", &fonts.m_SelectedIndex, fonts.m_vFontNames.data(),
                         static_cast<int>(fonts.m_vFontNames.size())))
        {
            editor.SaveState();
            pText->m_FontPath = fonts.m_vFonts[fonts.m_SelectedIndex].second;
            CModelService::UpdateModel(&entity, editor.m_Text);
            CEntityTextureService::MarkEntityBoundsDirty(&entity);
        }
    }
    else
    {
        ImGui::TextDisabled("%s", lang.Word("no_fonts_selected"));
    }

    if (!pText->m_FontPath.empty() && ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("%s", pText->m_FontPath.c_str());
    }

    ImGui::SameLine();
    if (ImGui::Button("...##Browse3dFont"))
    {
        const std::string browsedFont = BrowseForFileDialog(
            "Font Files (*.ttf;*.otf)", "Font Files (*.ttf;*.otf)\0*.ttf;*.otf\0All Files (*.*)\0*.*\0");
        if (!browsedFont.empty())
        {
            editor.SaveState();
            pText->m_FontPath = browsedFont;
            bool existsInList = false;
            for (size_t i = 0; i < fonts.m_vFonts.size(); ++i)
            {
                if (fonts.m_vFonts[i].second == browsedFont)
                {
                    fonts.m_SelectedIndex = static_cast<int>(i);
                    existsInList = true;
                    break;
                }
            }
            if (!existsInList)
            {
                const std::string customName = std::filesystem::path(browsedFont).stem().string();
                fonts.m_vFonts.emplace_back(customName.empty() ? browsedFont : customName, browsedFont);
                rebuildFontNamePtrs();
                fonts.m_SelectedIndex = static_cast<int>(fonts.m_vFonts.size()) - 1;
            }
            CModelService::UpdateModel(&entity, editor.m_Text);
            CEntityTextureService::MarkEntityBoundsDirty(&entity);
        }
    }
}

void CComponentUIHelper::DrawScriptComponent(CEditor& editor, CEntity& entity, CScriptComponent* pScript)
{
    if (!pScript)
    {
        return;
    }

    auto& scriptEngine = quark::script::CScriptEngine::Get();

    static double s_LastAutoRefreshTime = -10.0;
    static std::unordered_map<std::string, std::filesystem::file_time_type> s_HeaderWriteTimes;
    const double nowTime = GetTime();
    if (scriptEngine.GetAvailableScripts().empty() || (nowTime - s_LastAutoRefreshTime) >= 0.5)
    {
        s_LastAutoRefreshTime = nowTime;
        scriptEngine.RefreshAvailableScripts(editor.m_ProjectPath);
    }

    const auto& vAvailable = scriptEngine.GetAvailableScripts();

    if (!pScript->m_ScriptName.empty())
    {
        std::string headerPath = scriptEngine.FindScriptHeaderPath(pScript->m_ScriptName);
        if (headerPath.empty() && !pScript->m_ScriptPath.empty())
        {
            headerPath = pScript->m_ScriptPath;
        }
        if (!headerPath.empty())
        {
            std::error_code ec;
            const auto writeTime = std::filesystem::last_write_time(headerPath, ec);
            if (!ec)
            {
                const auto it = s_HeaderWriteTimes.find(headerPath);
                const bool needsSync =
                    (it == s_HeaderWriteTimes.end() || it->second != writeTime || pScript->m_vFields.empty());
                if (needsSync)
                {
                    s_HeaderWriteTimes[headerPath] = writeTime;
                    quark::script::SParsedScriptInfo headerInfo;
                    if (quark::script::CScriptHeaderParser::ParseHeader(headerPath, headerInfo))
                    {
                        pScript->SyncWithHeaderFields(headerInfo.m_vFields);
                    }
                }
            }
        }
    }

    auto formatFieldLabel = [](const std::string& rawName) -> std::string
    {
        std::string src = rawName;
        if (src.size() > 2 && src[0] == 'm' && src[1] == '_')
        {
            src = src.substr(2);
        }
        std::string pretty;
        pretty.reserve(src.size() + 8);
        for (size_t i = 0; i < src.size(); ++i)
        {
            const char ch = src[i];
            if (ch == '_')
            {
                if (!pretty.empty() && pretty.back() != ' ')
                {
                    pretty.push_back(' ');
                }
                continue;
            }
            if (i > 0 && ch >= 'A' && ch <= 'Z' && src[i - 1] >= 'a' && src[i - 1] <= 'z')
            {
                pretty.push_back(' ');
            }
            if (pretty.empty() || pretty.back() == ' ')
            {
                pretty.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
            }
            else
            {
                pretty.push_back(ch);
            }
        }
        return pretty.empty() ? rawName : pretty;
    };

    std::vector<std::string> vScriptNames;
    vScriptNames.push_back(lang.Word("none_script"));
    int selectedIndex = 0;

    for (size_t i = 0; i < vAvailable.size(); ++i)
    {
        vScriptNames.push_back(vAvailable[i].m_ClassName);
        if (vAvailable[i].m_ClassName == pScript->m_ScriptName)
        {
            selectedIndex = static_cast<int>(i) + 1;
        }
    }

    std::vector<const char*> vScriptNamePtrs;
    vScriptNamePtrs.reserve(vScriptNames.size());
    for (const auto& name : vScriptNames)
    {
        vScriptNamePtrs.push_back(name.c_str());
    }

    bool valueChanged = false;
    const ImGuiTableFlags tableFlags = ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoBordersInBody;
    if (ImGui::BeginTable("##ScriptPropsTable", 2, tableFlags))
    {
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch, 0.42f);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.58f);

        auto drawRowLabel = [](const char* pLabel, bool muted = false)
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            if (muted)
            {
                ImGui::TextDisabled("%s", pLabel);
            }
            else
            {
                ImGui::TextUnformatted(pLabel);
            }
            ImGui::TableSetColumnIndex(1);
        };

        drawRowLabel(lang.Word("script"), true);
        ImGui::SetNextItemWidth(-FLT_MIN);
        int comboIndex = selectedIndex;
        if (ImGui::Combo("##script_class", &comboIndex, vScriptNamePtrs.data(),
                         static_cast<int>(vScriptNamePtrs.size())))
        {
            editor.SaveState();
            if (comboIndex == 0)
            {
                pScript->m_ScriptName.clear();
                pScript->m_ScriptPath.clear();
                pScript->m_vFields.clear();
            }
            else
            {
                const auto& selectedInfo = vAvailable[comboIndex - 1];
                pScript->m_ScriptName = selectedInfo.m_ClassName;
                pScript->m_ScriptPath = selectedInfo.m_HeaderPath;
                pScript->SyncWithHeaderFields(selectedInfo.m_vFields);
            }
            editor.m_SceneDirty = true;
        }

        if (!pScript->m_ScriptName.empty())
        {
            for (size_t fIdx = 0; fIdx < pScript->m_vFields.size(); ++fIdx)
            {
                auto& field = pScript->m_vFields[fIdx];
                ImGui::PushID(static_cast<int>(fIdx));
                const std::string fieldLabel = formatFieldLabel(field.m_Name);
                drawRowLabel(fieldLabel.c_str());

                switch (field.m_Type)
                {
                    case quark::script::EScriptFieldType::FLOAT:
                    {
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        float val = field.m_FloatValue;
                        if (ImGui::DragFloat("##val", &val, 0.05f, 0.0f, 0.0f, "%g"))
                        {
                            field.m_FloatValue = val;
                            valueChanged = true;
                        }
                        if (ImGui::IsItemActivated())
                        {
                            editor.SaveState();
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::INT:
                    {
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        int val = field.m_IntValue;
                        if (ImGui::DragInt("##val", &val, 1))
                        {
                            field.m_IntValue = val;
                            valueChanged = true;
                        }
                        if (ImGui::IsItemActivated())
                        {
                            editor.SaveState();
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::BOOL:
                    {
                        bool val = field.m_BoolValue;
                        if (ImGui::Checkbox("##val", &val))
                        {
                            editor.SaveState();
                            field.m_BoolValue = val;
                            valueChanged = true;
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::STRING:
                    {
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        char aBuf[256];
                        size_t copied = field.m_StringValue.copy(aBuf, sizeof(aBuf) - 1);
                        aBuf[copied] = '\0';
                        if (ImGui::InputText("##val", aBuf, sizeof(aBuf)))
                        {
                            field.m_StringValue = aBuf;
                            valueChanged = true;
                        }
                        if (ImGui::IsItemActivated())
                        {
                            editor.SaveState();
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::VEC3:
                    {
                        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
                        const float labelW = ImGui::CalcTextSize("X").x + 4.0f;
                        const float availW = ImGui::GetContentRegionAvail().x;
                        const float fieldW = std::max(28.0f, (availW - (labelW + spacing) * 3.0f) / 3.0f);
                        float* apCoords[3] = { &field.m_Vec3Value.x, &field.m_Vec3Value.y, &field.m_Vec3Value.z };
                        const char* apAxes[3] = { "X", "Y", "Z" };
                        for (int a = 0; a < 3; ++a)
                        {
                            if (a > 0)
                            {
                                ImGui::SameLine(0.0f, spacing);
                            }
                            ImGui::AlignTextToFramePadding();
                            ImGui::TextUnformatted(apAxes[a]);
                            ImGui::SameLine(0.0f, 3.0f);
                            ImGui::SetNextItemWidth(fieldW);
                            ImGui::PushID(a);
                            if (ImGui::DragFloat("##axis", apCoords[a], 0.05f, 0.0f, 0.0f, "%g"))
                            {
                                valueChanged = true;
                            }
                            if (ImGui::IsItemActivated())
                            {
                                editor.SaveState();
                            }
                            ImGui::PopID();
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::COLOR:
                    {
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        float aCol[4] = { field.m_ColorValue.r / 255.0f, field.m_ColorValue.g / 255.0f,
                                          field.m_ColorValue.b / 255.0f, field.m_ColorValue.a / 255.0f };
                        if (ImGui::ColorEdit4("##val", aCol))
                        {
                            field.m_ColorValue = {
                                static_cast<unsigned char>(std::clamp(aCol[0] * 255.0f, 0.0f, 255.0f)),
                                static_cast<unsigned char>(std::clamp(aCol[1] * 255.0f, 0.0f, 255.0f)),
                                static_cast<unsigned char>(std::clamp(aCol[2] * 255.0f, 0.0f, 255.0f)),
                                static_cast<unsigned char>(std::clamp(aCol[3] * 255.0f, 0.0f, 255.0f))
                            };
                            valueChanged = true;
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::ENTITY_REF:
                    {
                        std::string currentLabel = lang.Word("none_entity");
                        if (field.m_EntityIdValue >= 0)
                        {
                            for (const auto& candidate : editor.m_Scene.m_vEntities)
                            {
                                if (candidate.m_Id == field.m_EntityIdValue)
                                {
                                    currentLabel = candidate.m_Name;
                                    break;
                                }
                            }
                        }
                        ImGui::SetNextItemWidth(-FLT_MIN);
                        if (ImGui::BeginCombo("##entity_ref", currentLabel.c_str()))
                        {
                            if (ImGui::Selectable(lang.Word("none_entity"), field.m_EntityIdValue < 0))
                            {
                                editor.SaveState();
                                field.m_EntityIdValue = -1;
                                valueChanged = true;
                            }
                            for (const auto& candidate : editor.m_Scene.m_vEntities)
                            {
                                const std::string itemLabel =
                                    candidate.m_Name + " (#" + std::to_string(candidate.m_Id) + ")";
                                const bool isSelected = (field.m_EntityIdValue == candidate.m_Id);
                                if (ImGui::Selectable(itemLabel.c_str(), isSelected))
                                {
                                    editor.SaveState();
                                    field.m_EntityIdValue = candidate.m_Id;
                                    valueChanged = true;
                                }
                            }
                            ImGui::EndCombo();
                        }
                        if (ImGui::BeginDragDropTarget())
                        {
                            if (const ImGuiPayload* pPayload = ImGui::AcceptDragDropPayload("ENTITY_INDEX"))
                            {
                                if (pPayload->IsDelivery() && pPayload->DataSize == sizeof(int))
                                {
                                    const int droppedIndex = *static_cast<const int*>(pPayload->Data);
                                    if (droppedIndex >= 0 &&
                                        droppedIndex < static_cast<int>(editor.m_Scene.m_vEntities.size()))
                                    {
                                        editor.SaveState();
                                        field.m_EntityIdValue = editor.m_Scene.m_vEntities[droppedIndex].m_Id;
                                        valueChanged = true;
                                    }
                                }
                            }
                            ImGui::EndDragDropTarget();
                        }
                        break;
                    }
                    case quark::script::EScriptFieldType::ASSET_REF:
                    {
                        char aAssetBuf[512] = {};
                        const size_t copied = field.m_AssetPathValue.copy(aAssetBuf, sizeof(aAssetBuf) - 1);
                        aAssetBuf[copied] = '\0';
                        ImGui::SetNextItemWidth(std::max(40.0f, ImGui::GetContentRegionAvail().x - 32.0f));
                        if (ImGui::InputText("##asset_ref_path", aAssetBuf, sizeof(aAssetBuf)))
                        {
                            field.m_AssetPathValue = aAssetBuf;
                            valueChanged = true;
                        }
                        const bool prefabOnly = field.m_AssetFilter == ".prefab";
                        if (prefabOnly && field.m_AssetPathValue.empty() && !ImGui::IsItemActive())
                        {
                            const ImVec2 hintMin = ImGui::GetItemRectMin();
                            ImGui::GetWindowDrawList()->AddText(ImVec2(hintMin.x + ImGui::GetStyle().FramePadding.x,
                                                                       hintMin.y + ImGui::GetStyle().FramePadding.y),
                                                                ImGui::GetColorU32(ImGuiCol_TextDisabled),
                                                                lang.Word("none_prefab"));
                        }
                        const std::filesystem::path& draggedAsset = editor.m_Ui.m_AssetBrowser.m_Drag.m_FilePath;
                        if (editor.m_Ui.m_Layout.m_FileDragging &&
                            ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                            ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !draggedAsset.empty() &&
                            (field.m_AssetFilter.empty() || draggedAsset.extension() == field.m_AssetFilter))
                        {
                            editor.SaveState();
                            const std::filesystem::path resourceDir =
                                std::filesystem::path(editor.m_ProjectPath) / "resources";
                            const std::string relativeAsset = draggedAsset.lexically_normal()
                                                                  .lexically_relative(resourceDir.lexically_normal())
                                                                  .generic_string();
                            field.m_AssetPathValue = relativeAsset.empty() || relativeAsset.rfind("..", 0) == 0
                                ? draggedAsset.generic_string()
                                : relativeAsset;
                            valueChanged = true;
                        }
                        ImGui::SameLine(0.0f, 4.0f);
                        if (ImGui::Button("...##browse_asset_ref"))
                        {
                            const std::string browsed = prefabOnly
                                ? BrowseForFileDialog("Prefab Files (*.prefab)",
                                                      "Prefab Files (*.prefab)\0*.prefab\0All Files (*.*)\0*.*\0")
                                : BrowseForFileDialog(
                                      "Asset Files (*.prefab;*.png;*.jpg;*.wav;*.ogg;*.obj;*.glb)",
                                      "Asset Files "
                                      "(*.prefab;*.png;*.jpg;*.wav;*.ogg;*.obj;*.glb)\0*.prefab;*.png;*."
                                      "jpg;*.wav;*.ogg;*.obj;*.glb\0All Files (*.*)\0*.*\0");
                            if (!browsed.empty())
                            {
                                editor.SaveState();
                                field.m_AssetPathValue = browsed;
                                valueChanged = true;
                            }
                        }
                        break;
                    }
                }

                ImGui::PopID();
            }
        }

        ImGui::EndTable();
    }

    if (!pScript->m_ScriptName.empty())
    {
        std::string resolvedHeader = scriptEngine.FindScriptHeaderPath(pScript->m_ScriptName);
        if (resolvedHeader.empty())
        {
            resolvedHeader = pScript->m_ScriptPath;
        }
        std::string openTarget = resolvedHeader;
        if (!openTarget.empty())
        {
            std::filesystem::path p(openTarget);
            std::error_code ec;
            const std::filesystem::path cppCandidate = p.parent_path() / (p.stem().string() + ".cpp");
            if (std::filesystem::is_regular_file(cppCandidate, ec) && !ec)
            {
                openTarget = cppCandidate.string();
            }
        }

        ImGui::Spacing();
        ImGui::BeginDisabled(openTarget.empty());
        if (ImGui::Button(lang.Word("open_in_editor")))
        {
            if (CDesktopIntegration::OpenFileInCodeEditor(openTarget))
            {
                editor.SetStatusMessage(
                    TextFormat("Opened script: %s", std::filesystem::path(openTarget).filename().string().c_str()));
            }
        }
        ImGui::EndDisabled();

        ImGui::SameLine();
        ImGui::BeginDisabled(pScript->m_vFields.empty() || resolvedHeader.empty());
        if (ImGui::Button(lang.Word("reset_fields")))
        {
            quark::script::SParsedScriptInfo headerInfo;
            if (quark::script::CScriptHeaderParser::ParseHeader(resolvedHeader, headerInfo))
            {
                editor.SaveState();
                pScript->m_vFields.clear();
                pScript->SyncWithHeaderFields(headerInfo.m_vFields);
                valueChanged = true;
                editor.SetStatusMessage(TextFormat("Reset fields for %s", pScript->m_ScriptName.c_str()));
            }
        }
        ImGui::EndDisabled();
    }

    if (valueChanged)
    {
        editor.m_SceneDirty = true;
        if (editor.m_IsPlaying && pScript->m_pInstance)
        {
            quark::script::CScriptEngine::Get().ApplyScriptFields(*pScript);
        }
    }
}

namespace
{
    bool EditGuiColor4(CEditor& editor, const char* pLabel, Color& c)
    {
        static ImGuiID s_ActiveColorEditId = 0;
        float aRgba[4] = { c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f };
        const ImGuiID currentId = ImGui::GetID(pLabel);
        const bool colorChanged = ImGui::ColorEdit4(pLabel, aRgba, ImGuiColorEditFlags_NoInputs);
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
            s_ActiveColorEditId = currentId;
        }
        if (colorChanged)
        {
            if (s_ActiveColorEditId != currentId)
            {
                editor.SaveState();
                s_ActiveColorEditId = currentId;
            }
            c.r = static_cast<unsigned char>(std::clamp(aRgba[0] * 255.0f, 0.0f, 255.0f));
            c.g = static_cast<unsigned char>(std::clamp(aRgba[1] * 255.0f, 0.0f, 255.0f));
            c.b = static_cast<unsigned char>(std::clamp(aRgba[2] * 255.0f, 0.0f, 255.0f));
            c.a = static_cast<unsigned char>(std::clamp(aRgba[3] * 255.0f, 0.0f, 255.0f));
            return true;
        }
        if (s_ActiveColorEditId == currentId && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive())
        {
            s_ActiveColorEditId = 0;
        }
        return false;
    }

    using TEntityFilter = std::function<bool(const CEntity&)>;
    using TEntityTypeLabel = std::function<std::string(const CEntity&)>;

    struct SPropertyGrid
    {
        CEditor* m_pEditor = nullptr;
        CEntity* m_pEntity = nullptr;
        bool m_Changed = false;
    };

    constexpr float PROPERTY_INDENT = 14.0f;
    constexpr int MIN_ORDER_IN_LAYER = -32768;
    constexpr int MAX_ORDER_IN_LAYER = 32767;
    const char* const A_BUILTIN_SPRITES[] = { "UISprite", "Background", "Knob", "Checkmark", "UIMask" };

    template <size_t N> std::array<const char*, N> TranslatedNames(const char* const (&apKeys)[N])
    {
        std::array<const char*, N> apNames{};
        for (size_t i = 0; i < N; ++i)
        {
            apNames[i] = lang.Word(apKeys[i]);
        }
        return apNames;
    }

    bool BeginPropertyGrid(const char* pId)
    {
        if (!ImGui::BeginTable(pId, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoBordersInBody))
        {
            return false;
        }
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch, 0.42f);
        ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch, 0.58f);
        return true;
    }

    void PropertyLabel(const char* pLabel, int indentLevel)
    {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const float indent = static_cast<float>(indentLevel) * PROPERTY_INDENT;
        if (indent > 0.0f)
        {
            ImGui::Indent(indent);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(pLabel);
        if (indent > 0.0f)
        {
            ImGui::Unindent(indent);
        }
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-FLT_MIN);
    }

    void PropertySpacer()
    {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::Dummy(ImVec2(0.0f, ImGui::GetStyle().ItemSpacing.y));
        ImGui::TableNextColumn();
    }

    void TrackActivation(SPropertyGrid& grid)
    {
        if (ImGui::IsItemActivated())
        {
            grid.m_pEditor->SaveState();
        }
    }

    bool PropertyCheckbox(SPropertyGrid& grid, const char* pLabel, bool& value, int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        bool edited = value;
        const bool changed = ImGui::Checkbox("##value", &edited);
        ImGui::PopID();
        if (changed)
        {
            grid.m_pEditor->SaveState();
            value = edited;
            grid.m_Changed = true;
        }
        return changed;
    }

    bool PropertyFloat(SPropertyGrid& grid, const char* pLabel, float& value, float speed, float minValue,
                       float maxValue, int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        float edited = value;
        const bool changed = ImGui::DragFloat("##value", &edited, speed, minValue, maxValue, "%g");
        TrackActivation(grid);
        ImGui::PopID();
        if (changed)
        {
            value = minValue < maxValue ? std::clamp(edited, minValue, maxValue) : edited;
            grid.m_Changed = true;
        }
        return changed;
    }

    bool PropertyInt(SPropertyGrid& grid, const char* pLabel, int& value, int minValue, int maxValue,
                     int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        int edited = value;
        const bool changed = ImGui::DragInt("##value", &edited, 0.2f, minValue, maxValue);
        TrackActivation(grid);
        ImGui::PopID();
        if (changed)
        {
            value = minValue < maxValue ? std::clamp(edited, minValue, maxValue) : edited;
            grid.m_Changed = true;
        }
        return changed;
    }

    bool PropertySlider(SPropertyGrid& grid, const char* pLabel, float& value, float minValue, float maxValue,
                        int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        float edited = value;
        const bool changed = ImGui::SliderFloat("##value", &edited, minValue, maxValue, "%g");
        TrackActivation(grid);
        ImGui::PopID();
        if (changed)
        {
            value = edited;
            grid.m_Changed = true;
        }
        return changed;
    }

    float AxisFieldWidth(float labelsWidth, int fieldCount)
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float gaps = style.ItemInnerSpacing.x * static_cast<float>(fieldCount * 3 - 2);
        const float border = std::max(1.0f, style.FrameBorderSize) * 2.0f;
        const float available = ImGui::GetContentRegionAvail().x - labelsWidth - gaps - border;
        return std::max(24.0f, std::floor(available / static_cast<float>(fieldCount)));
    }

    bool PropertyPair(SPropertyGrid& grid, const char* pLabel, float& first, float& second, float speed,
                      const char* pFirstLabel, const char* pSecondLabel, int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float fieldWidth =
            AxisFieldWidth(ImGui::CalcTextSize(pFirstLabel).x + ImGui::CalcTextSize(pSecondLabel).x, 2);
        bool changed = false;
        ImGui::TextUnformatted(pFirstLabel);
        ImGui::SameLine(0.0f, spacing);
        ImGui::SetNextItemWidth(fieldWidth);
        changed |= ImGui::DragFloat("##first", &first, speed, 0.0f, 0.0f, "%g");
        TrackActivation(grid);
        ImGui::SameLine(0.0f, spacing * 2.0f);
        ImGui::TextUnformatted(pSecondLabel);
        ImGui::SameLine(0.0f, spacing);
        ImGui::SetNextItemWidth(fieldWidth);
        changed |= ImGui::DragFloat("##second", &second, speed, 0.0f, 0.0f, "%g");
        TrackActivation(grid);
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    bool PropertyVec2(SPropertyGrid& grid, const char* pLabel, Vec2& value, float speed, int indentLevel = 0)
    {
        return PropertyPair(grid, pLabel, value.x, value.y, speed, "X", "Y", indentLevel);
    }

    bool PropertyVec3(SPropertyGrid& grid, const char* pLabel, Vec3& value, float speed, int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const char* apAxisLabels[3] = { "X", "Y", "Z" };
        float labelsWidth = 0.0f;
        for (const char* pAxisLabel : apAxisLabels)
        {
            labelsWidth += ImGui::CalcTextSize(pAxisLabel).x;
        }
        const float fieldWidth = AxisFieldWidth(labelsWidth, 3);
        float* apValues[3] = { &value.x, &value.y, &value.z };
        bool changed = false;
        for (int axis = 0; axis < 3; ++axis)
        {
            if (axis > 0)
            {
                ImGui::SameLine(0.0f, spacing * 2.0f);
            }
            ImGui::TextUnformatted(apAxisLabels[axis]);
            ImGui::SameLine(0.0f, spacing);
            ImGui::SetNextItemWidth(fieldWidth);
            ImGui::PushID(axis);
            changed |= ImGui::DragFloat("##axis", apValues[axis], speed, 0.0f, 0.0f, "%g");
            TrackActivation(grid);
            ImGui::PopID();
        }
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    bool PropertyBoolPair(SPropertyGrid& grid, const char* pLabel, bool& first, bool& second, int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        bool editedFirst = first;
        bool editedSecond = second;
        bool changed = ImGui::Checkbox(lang.Word("width"), &editedFirst);
        ImGui::SameLine();
        changed |= ImGui::Checkbox(lang.Word("height"), &editedSecond);
        ImGui::PopID();
        if (changed)
        {
            grid.m_pEditor->SaveState();
            first = editedFirst;
            second = editedSecond;
            grid.m_Changed = true;
        }
        return changed;
    }

    bool PropertyColor(SPropertyGrid& grid, const char* pLabel, Color& value, int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        const ImVec4 swatch(value.r / 255.0f, value.g / 255.0f, value.b / 255.0f, value.a / 255.0f);
        if (ImGui::ColorButton("##swatch", swatch, ImGuiColorEditFlags_AlphaPreviewHalf,
                               ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight())))
        {
            grid.m_pEditor->SaveState();
            ImGui::OpenPopup("##picker");
        }
        bool changed = false;
        if (ImGui::BeginPopup("##picker"))
        {
            float aRgba[4] = { value.r / 255.0f, value.g / 255.0f, value.b / 255.0f, value.a / 255.0f };
            if (ImGui::ColorPicker4("##picker4", aRgba,
                                    ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf))
            {
                const auto toByte = [](float channel)
                {
                    return static_cast<unsigned char>(std::clamp(std::lround(channel * 255.0f), 0l, 255l));
                };
                value = { toByte(aRgba[0]), toByte(aRgba[1]), toByte(aRgba[2]), toByte(aRgba[3]) };
                changed = true;
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    template <typename TEnum>
    bool PropertyEnum(SPropertyGrid& grid, const char* pLabel, TEnum& value, const char* const* apNames, int count,
                      int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        int index = std::clamp(static_cast<int>(value), 0, count - 1);
        const bool changed = ImGui::Combo("##value", &index, apNames, count);
        ImGui::PopID();
        if (!changed || index == static_cast<int>(value))
        {
            return false;
        }
        grid.m_pEditor->SaveState();
        value = static_cast<TEnum>(index);
        grid.m_Changed = true;
        return true;
    }

    bool PropertyText(SPropertyGrid& grid, const char* pLabel, std::string& value, int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        char aBuffer[512] = {};
        std::snprintf(aBuffer, sizeof(aBuffer), "%s", value.c_str());
        const bool changed = ImGui::InputText("##value", aBuffer, sizeof(aBuffer));
        TrackActivation(grid);
        ImGui::PopID();
        if (changed)
        {
            value = aBuffer;
            grid.m_Changed = true;
        }
        return changed;
    }

    std::string GraphicTypeLabel(const CEntity& entity)
    {
        if (entity.GetImageComponent())
        {
            return "Image";
        }
        if (entity.GetTextComponent())
        {
            return "Text";
        }
        if (entity.GetPanelComponent())
        {
            return "Panel";
        }
        return "Graphic";
    }

    bool IsGraphicEntity(const CEntity& entity)
    {
        return entity.GetImageComponent() || entity.GetTextComponent() || entity.GetPanelComponent();
    }

    bool IsSelectableEntity(const CEntity& entity)
    {
        return entity.GetButtonComponent() || entity.GetSliderComponent() || entity.GetToggleComponent();
    }

    bool AssignDroppedEntity(SPropertyGrid& grid, int& entityId, const TEntityFilter& fnFilter)
    {
        if (!ImGui::BeginDragDropTarget())
        {
            return false;
        }
        bool changed = false;
        if (const ImGuiPayload* pPayload = ImGui::AcceptDragDropPayload("ENTITY_INDEX"))
        {
            CScene& scene = grid.m_pEditor->m_Scene;
            const int droppedIndex = pPayload->DataSize == sizeof(int) ? *static_cast<const int*>(pPayload->Data) : -1;
            if (pPayload->IsDelivery() && droppedIndex >= 0 &&
                droppedIndex < static_cast<int>(scene.m_vEntities.size()) && fnFilter(scene.m_vEntities[droppedIndex]))
            {
                grid.m_pEditor->SaveState();
                entityId = scene.m_vEntities[droppedIndex].m_Id;
                changed = true;
            }
        }
        ImGui::EndDragDropTarget();
        return changed;
    }

    bool EntityReferenceCombo(SPropertyGrid& grid, int& entityId, const std::string& noneLabel,
                              const TEntityFilter& fnFilter, const TEntityTypeLabel& fnTypeLabel)
    {
        CScene& scene = grid.m_pEditor->m_Scene;
        const int currentIndex = scene.FindEntityIndexById(entityId);
        const std::string preview = currentIndex >= 0
            ? scene.m_vEntities[currentIndex].m_Name + " (" + fnTypeLabel(scene.m_vEntities[currentIndex]) + ")"
            : noneLabel;
        bool changed = false;
        if (ImGui::BeginCombo("##reference", preview.c_str()))
        {
            if (ImGui::Selectable(noneLabel.c_str(), currentIndex < 0) && entityId != -1)
            {
                grid.m_pEditor->SaveState();
                entityId = -1;
                changed = true;
            }
            for (int candidateIndex = 0; candidateIndex < static_cast<int>(scene.m_vEntities.size()); ++candidateIndex)
            {
                const CEntity& candidate = scene.m_vEntities[candidateIndex];
                if (!fnFilter(candidate))
                {
                    continue;
                }
                ImGui::PushID(candidateIndex);
                const std::string itemLabel = candidate.m_Name + " (" + fnTypeLabel(candidate) + ")";
                if (ImGui::Selectable(itemLabel.c_str(), candidateIndex == currentIndex) && candidate.m_Id != entityId)
                {
                    grid.m_pEditor->SaveState();
                    entityId = candidate.m_Id;
                    changed = true;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        changed |= AssignDroppedEntity(grid, entityId, fnFilter);
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    bool PropertyEntityReference(SPropertyGrid& grid, const char* pLabel, int& entityId, const char* pTypeLabel,
                                 const TEntityFilter& fnFilter, int indentLevel = 0,
                                 const TEntityTypeLabel& fnTypeLabel = {})
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        const std::string typeLabel = pTypeLabel;
        const TEntityTypeLabel fnLabel = fnTypeLabel ? fnTypeLabel : [typeLabel](const CEntity&)
        {
            return typeLabel;
        };
        const bool changed = EntityReferenceCombo(
            grid, entityId, TextFormat(lang.Word("none_of_type"), typeLabel.c_str()), fnFilter, fnLabel);
        ImGui::PopID();
        return changed;
    }

    void RefreshProjectFiles(CEditor& editor, std::vector<std::string>& vPaths,
                             bool (*pfnAccept)(const std::string& extension))
    {
        vPaths.clear();
        std::error_code error;
        const std::filesystem::path projectPath(editor.m_ProjectPath);
        if (!std::filesystem::is_directory(projectPath, error))
        {
            return;
        }
        for (std::filesystem::recursive_directory_iterator it(projectPath, error), end; !error && it != end;
             it.increment(error))
        {
            if (!it->is_regular_file(error))
            {
                continue;
            }
            std::string extension = it->path().extension().string();
            std::transform(extension.begin(), extension.end(), extension.begin(),
                           [](unsigned char character)
                           {
                               return static_cast<char>(std::tolower(character));
                           });
            if (pfnAccept(extension))
            {
                vPaths.push_back(it->path().generic_string());
            }
        }
        std::sort(vPaths.begin(), vPaths.end());
    }

    bool IsSpriteExtension(const std::string& extension)
    {
        return extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".bmp" ||
            extension == ".tga";
    }

    void RefreshSpritePaths(CEditor& editor)
    {
        RefreshProjectFiles(editor, editor.m_Ui.m_Inspector.m_vSpritePaths, &IsSpriteExtension);
    }

    std::string ToResourceRelativePath(const CEditor& editor, const std::filesystem::path& path)
    {
        const std::filesystem::path resourceDir = std::filesystem::path(editor.m_ProjectPath) / "resources";
        const std::string relative =
            path.lexically_normal().lexically_relative(resourceDir.lexically_normal()).generic_string();
        return relative.empty() || relative.rfind("..", 0) == 0 ? path.generic_string() : relative;
    }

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

    bool PropertySprite(SPropertyGrid& grid, const char* pLabel, std::string& spritePath, int indentLevel = 0)
    {
        PropertyLabel(pLabel, indentLevel);
        ImGui::PushID(pLabel);
        CEditor& editor = *grid.m_pEditor;
        const std::string preview = spritePath.empty() ? std::string(lang.Word("none_sprite"))
                                                       : std::filesystem::path(spritePath).stem().string();
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float browseWidth = ImGui::CalcTextSize("...").x + ImGui::GetStyle().FramePadding.x * 2.0f;
        ImGui::SetNextItemWidth(std::max(40.0f, ImGui::GetContentRegionAvail().x - browseWidth - spacing));
        bool changed = false;
        const auto assign = [&](const std::string& newPath)
        {
            if (newPath != spritePath)
            {
                editor.SaveState();
                spritePath = newPath;
                changed = true;
            }
        };
        if (ImGui::BeginCombo("##sprite", preview.c_str(), ImGuiComboFlags_HeightLarge))
        {
            if (ImGui::IsWindowAppearing())
            {
                RefreshSpritePaths(editor);
            }
            if (ImGui::Selectable(lang.Word("none_sprite"), spritePath.empty()))
            {
                assign("");
            }
            for (const char* pBuiltin : A_BUILTIN_SPRITES)
            {
                if (ImGui::Selectable(pBuiltin, spritePath == pBuiltin))
                {
                    assign(pBuiltin);
                }
            }
            if (!editor.m_Ui.m_Inspector.m_vSpritePaths.empty())
            {
                ImGui::Separator();
            }
            for (const std::string& path : editor.m_Ui.m_Inspector.m_vSpritePaths)
            {
                const std::string itemLabel = std::filesystem::path(path).filename().string() + "##" + path;
                if (ImGui::Selectable(itemLabel.c_str(), spritePath == path))
                {
                    assign(path);
                }
                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip("%s", path.c_str());
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button("..."))
        {
            const std::string browsed = BrowseForFileDialog(
                "Image Files (*.png;*.jpg;*.jpeg;*.bmp;*.tga)",
                "Image Files (*.png;*.jpg;*.jpeg;*.bmp;*.tga)\0*.png;*.jpg;*.jpeg;*.bmp;*.tga\0All Files (*.*)\0*.*\0");
            if (!browsed.empty())
            {
                assign(browsed);
            }
        }
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    bool DrawPersistentCalls(SPropertyGrid& grid, const char* pTitle, std::vector<SUiPersistentCall>& vCalls)
    {
        CEditor& editor = *grid.m_pEditor;
        bool changed = false;
        ImGui::PushID(pTitle);
        const ImGuiStyle& style = ImGui::GetStyle();
        ImGui::Spacing();
        ImGui::TextUnformatted(pTitle);
        const int rowCount = std::max(1, static_cast<int>(vCalls.size()));
        const float boxHeight =
            static_cast<float>(rowCount) * ImGui::GetFrameHeightWithSpacing() + style.WindowPadding.y * 2.0f;
        ImGui::BeginChild("##calls", ImVec2(-FLT_MIN, boxHeight), ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_NoScrollbar);
        if (vCalls.empty())
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", lang.Word("list_is_empty"));
        }
        const TEntityFilter fnHasScript = [](const CEntity& candidate)
        {
            return candidate.GetScriptComponent() != nullptr;
        };
        const TEntityTypeLabel fnScriptLabel = [](const CEntity&)
        {
            return std::string(lang.Word("script"));
        };
        for (size_t callIndex = 0; callIndex < vCalls.size(); ++callIndex)
        {
            SUiPersistentCall& call = vCalls[callIndex];
            ImGui::PushID(static_cast<int>(callIndex));
            const float halfWidth = (ImGui::GetContentRegionAvail().x - style.ItemSpacing.x) * 0.5f;
            ImGui::SetNextItemWidth(halfWidth);
            changed |=
                EntityReferenceCombo(grid, call.m_TargetEntityId, lang.Word("self_script"), fnHasScript, fnScriptLabel);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-FLT_MIN);
            char aAction[256] = {};
            std::snprintf(aAction, sizeof(aAction), "%s", call.m_Action.c_str());
            if (ImGui::InputTextWithHint("##action", lang.Word("action"), aAction, sizeof(aAction)))
            {
                call.m_Action = aAction;
                changed = true;
            }
            TrackActivation(grid);
            ImGui::PopID();
        }
        ImGui::EndChild();

        const float buttonWidth = ImGui::GetFrameHeight() * 1.4f;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - buttonWidth * 2.0f -
                             style.ItemSpacing.x);
        if (ImGui::Button("+", ImVec2(buttonWidth, 0.0f)))
        {
            editor.SaveState();
            vCalls.push_back({});
            changed = true;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(vCalls.empty());
        if (ImGui::Button("-", ImVec2(buttonWidth, 0.0f)))
        {
            editor.SaveState();
            vCalls.pop_back();
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    const char* const A_TRANSITION_KEYS[] = { "none", "color_tint", "sprite_swap", "animation" };
    const char* const A_NAVIGATION_KEYS[] = { "none", "horizontal", "vertical", "automatic", "explicit" };
    const char* const A_CHILD_ALIGNMENT_KEYS[] = { "upper_left",  "upper_center",  "upper_right",
                                                   "middle_left", "middle_center", "middle_right",
                                                   "lower_left",  "lower_center",  "lower_right" };

    void DrawSelectableProperties(SPropertyGrid& grid, SUiSelectable& selectable)
    {
        PropertyCheckbox(grid, lang.Word("interactable"), selectable.m_Interactable);
        PropertyEnum(grid, lang.Word("transition"), selectable.m_Transition, TranslatedNames(A_TRANSITION_KEYS).data(),
                     IM_ARRAYSIZE(A_TRANSITION_KEYS));
        const TEntityFilter fnImageFilter = [](const CEntity& candidate)
        {
            return candidate.GetImageComponent() != nullptr;
        };
        switch (selectable.m_Transition)
        {
            case EUiTransition::NONE:
                break;
            case EUiTransition::COLOR_TINT:
                PropertyEntityReference(grid, lang.Word("target_graphic"), selectable.m_TargetGraphicId, "Graphic",
                                        IsGraphicEntity, 1, GraphicTypeLabel);
                PropertyColor(grid, lang.Word("normal_color"), selectable.m_Colors.m_NormalColor, 1);
                PropertyColor(grid, lang.Word("highlighted_color"), selectable.m_Colors.m_HighlightedColor, 1);
                PropertyColor(grid, lang.Word("pressed_color"), selectable.m_Colors.m_PressedColor, 1);
                PropertyColor(grid, lang.Word("selected_color"), selectable.m_Colors.m_SelectedColor, 1);
                PropertyColor(grid, lang.Word("disabled_color"), selectable.m_Colors.m_DisabledColor, 1);
                PropertySlider(grid, lang.Word("color_multiplier"), selectable.m_Colors.m_ColorMultiplier, 1.0f, 5.0f,
                               1);
                PropertyFloat(grid, lang.Word("fade_duration"), selectable.m_Colors.m_FadeDuration, 0.01f, 0.0f, 10.0f,
                              1);
                break;
            case EUiTransition::SPRITE_SWAP:
                PropertyEntityReference(grid, lang.Word("target_graphic"), selectable.m_TargetGraphicId, "Image",
                                        fnImageFilter, 1);
                PropertySprite(grid, lang.Word("highlighted_sprite"), selectable.m_SpriteState.m_HighlightedSprite, 1);
                PropertySprite(grid, lang.Word("pressed_sprite"), selectable.m_SpriteState.m_PressedSprite, 1);
                PropertySprite(grid, lang.Word("selected_sprite"), selectable.m_SpriteState.m_SelectedSprite, 1);
                PropertySprite(grid, lang.Word("disabled_sprite"), selectable.m_SpriteState.m_DisabledSprite, 1);
                break;
            case EUiTransition::ANIMATION:
                PropertyText(grid, lang.Word("normal_trigger"), selectable.m_AnimationTriggers.m_NormalTrigger, 1);
                PropertyText(grid, lang.Word("highlighted_trigger"),
                             selectable.m_AnimationTriggers.m_HighlightedTrigger, 1);
                PropertyText(grid, lang.Word("pressed_trigger"), selectable.m_AnimationTriggers.m_PressedTrigger, 1);
                PropertyText(grid, lang.Word("selected_trigger"), selectable.m_AnimationTriggers.m_SelectedTrigger, 1);
                PropertyText(grid, lang.Word("disabled_trigger"), selectable.m_AnimationTriggers.m_DisabledTrigger, 1);
                break;
        }

        PropertySpacer();
        SUiNavigation& navigation = selectable.m_Navigation;
        PropertyEnum(grid, lang.Word("navigation"), navigation.m_Mode, TranslatedNames(A_NAVIGATION_KEYS).data(),
                     IM_ARRAYSIZE(A_NAVIGATION_KEYS));
        if (navigation.m_Mode == EUiNavigation::HORIZONTAL || navigation.m_Mode == EUiNavigation::VERTICAL)
        {
            PropertyCheckbox(grid, lang.Word("wrap_around"), navigation.m_WrapAround, 1);
        }
        if (navigation.m_Mode == EUiNavigation::EXPLICIT)
        {
            PropertyEntityReference(grid, lang.Word("select_on_up"), navigation.m_aSelectOnIds[0], "Selectable",
                                    IsSelectableEntity, 1);
            PropertyEntityReference(grid, lang.Word("select_on_down"), navigation.m_aSelectOnIds[2], "Selectable",
                                    IsSelectableEntity, 1);
            PropertyEntityReference(grid, lang.Word("select_on_left"), navigation.m_aSelectOnIds[3], "Selectable",
                                    IsSelectableEntity, 1);
            PropertyEntityReference(grid, lang.Word("select_on_right"), navigation.m_aSelectOnIds[1], "Selectable",
                                    IsSelectableEntity, 1);
        }
    }

    bool DrawFontRow(SPropertyGrid& grid, std::string& font)
    {
        CEditor& editor = *grid.m_pEditor;
        SFontPickerState& fonts = editor.m_Ui.m_FontPicker;
        if (!fonts.m_Scanned)
        {
            fonts.m_vFonts = CFreetypeTextMesh::GetSystemFonts();
            fonts.m_Scanned = true;
        }
        const auto equalsIgnoreCase = [](const std::string& first, const std::string& second)
        {
            return first.size() == second.size() &&
                std::equal(first.begin(), first.end(), second.begin(),
                           [](char firstChar, char secondChar)
                           {
                               return std::tolower(static_cast<unsigned char>(firstChar)) ==
                                   std::tolower(static_cast<unsigned char>(secondChar));
                           });
        };
        const bool isDefault = font.empty() || equalsIgnoreCase(font, "Default (Rubik)") || font == "Arial";
        const std::string fontStem = std::filesystem::path(font).stem().string();
        int selectedIndex = -1;
        for (size_t i = 0; !isDefault && i < fonts.m_vFonts.size(); ++i)
        {
            if (fonts.m_vFonts[i].second == font || equalsIgnoreCase(fonts.m_vFonts[i].first, font) ||
                (!fontStem.empty() && equalsIgnoreCase(fonts.m_vFonts[i].first, fontStem)))
            {
                selectedIndex = static_cast<int>(i);
                break;
            }
        }
        const std::string preview = isDefault ? std::string(lang.Word("default_rubik"))
                                              : (selectedIndex >= 0 ? fonts.m_vFonts[selectedIndex].first : fontStem);

        PropertyLabel(lang.Word("font"), 0);
        ImGui::PushID("Font");
        bool changed = false;
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float browseWidth = ImGui::CalcTextSize("...").x + ImGui::GetStyle().FramePadding.x * 2.0f;
        ImGui::SetNextItemWidth(std::max(40.0f, ImGui::GetContentRegionAvail().x - browseWidth - spacing));
        if (ImGui::BeginCombo("##font", preview.c_str(), ImGuiComboFlags_HeightLarge))
        {
            if (ImGui::Selectable(lang.Word("default_rubik"), isDefault) && !isDefault)
            {
                editor.SaveState();
                font = "Default (Rubik)";
                changed = true;
            }
            for (size_t i = 0; i < fonts.m_vFonts.size(); ++i)
            {
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::Selectable(fonts.m_vFonts[i].first.c_str(), static_cast<int>(i) == selectedIndex) &&
                    fonts.m_vFonts[i].second != font)
                {
                    editor.SaveState();
                    font = fonts.m_vFonts[i].second;
                    changed = true;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if (!isDefault && ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", font.c_str());
        }
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button("..."))
        {
            const std::string browsedFont = BrowseForFileDialog(
                "Font Files (*.ttf;*.otf)", "Font Files (*.ttf;*.otf)\0*.ttf;*.otf\0All Files (*.*)\0*.*\0");
            if (!browsedFont.empty())
            {
                editor.SaveState();
                font = browsedFont;
                changed = true;
            }
        }
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    bool DrawMaterialRow(SPropertyGrid& grid, std::string& material)
    {
        CEditor& editor = *grid.m_pEditor;
        SMaterialPickerState& picker = editor.m_Ui.m_MaterialPicker;
        if (picker.m_NeedsUpdate)
        {
            picker.m_vMaterialPaths = GetAllMaterialsInProject(editor.m_ProjectPath);
            picker.m_NeedsUpdate = false;
        }
        const bool isNone = material.empty() || material == "None" || material == "None (Material)";
        const std::string preview = isNone ? std::string(lang.Word("none_material"))
                                           : std::filesystem::path(material).filename().generic_string();
        PropertyLabel(lang.Word("material"), 0);
        ImGui::PushID("Material");
        bool changed = false;
        if (ImGui::BeginCombo("##material", preview.c_str()))
        {
            if (ImGui::Selectable(lang.Word("none_material"), isNone) && !isNone)
            {
                editor.SaveState();
                material = "None (Material)";
                changed = true;
            }
            for (size_t i = 0; i < picker.m_vMaterialPaths.size(); ++i)
            {
                const std::string& path = picker.m_vMaterialPaths[i];
                if (path == "None" || path == "None (Material)")
                {
                    continue;
                }
                ImGui::PushID(static_cast<int>(i));
                const std::string itemLabel = std::filesystem::path(path).filename().generic_string();
                if (ImGui::Selectable(itemLabel.c_str(), path == material) && path != material)
                {
                    editor.SaveState();
                    material = path;
                    changed = true;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
        if (changed)
        {
            grid.m_Changed = true;
        }
        return changed;
    }

    bool DrawPaddingRows(SPropertyGrid& grid, SUiLayoutPadding& padding)
    {
        PropertyLabel(lang.Word("slice_padding"), 0);
        bool changed = false;
        changed |= PropertyFloat(grid, lang.Word("left"), padding.m_Left, 1.0f, 0.0f, 0.0f, 1);
        changed |= PropertyFloat(grid, lang.Word("right"), padding.m_Right, 1.0f, 0.0f, 0.0f, 1);
        changed |= PropertyFloat(grid, lang.Word("top"), padding.m_Top, 1.0f, 0.0f, 0.0f, 1);
        changed |= PropertyFloat(grid, lang.Word("bottom"), padding.m_Bottom, 1.0f, 0.0f, 0.0f, 1);
        return changed;
    }
} // anonymous

namespace
{
    struct SAnchorPresetAxis
    {
        const char* m_pName;
        float m_Min;
        float m_Max;
    };

    const SAnchorPresetAxis A_HORIZONTAL_PRESETS[] = {
        { "left", 0.0f, 0.0f }, { "center", 0.5f, 0.5f }, { "right", 1.0f, 1.0f }, { "stretch", 0.0f, 1.0f }
    };
    const SAnchorPresetAxis A_VERTICAL_PRESETS[] = {
        { "top", 1.0f, 1.0f }, { "middle", 0.5f, 0.5f }, { "bottom", 0.0f, 0.0f }, { "stretch", 0.0f, 1.0f }
    };

    int FindAnchorPreset(const SAnchorPresetAxis* aPresets, float anchorMin, float anchorMax)
    {
        for (int i = 0; i < 4; ++i)
        {
            if (std::abs(aPresets[i].m_Min - anchorMin) < 0.0001f && std::abs(aPresets[i].m_Max - anchorMax) < 0.0001f)
            {
                return i;
            }
        }
        return -1;
    }

    void DrawAnchorPresetIcon(ImDrawList* pDrawList, const ImVec2& min, const ImVec2& max, int horizontal, int vertical,
                              bool highlighted)
    {
        const ImU32 frameColor = highlighted ? IM_COL32(220, 220, 220, 255) : IM_COL32(150, 150, 150, 255);
        const ImU32 anchorColor = IM_COL32(230, 80, 80, 255);
        const ImU32 rectColor = IM_COL32(200, 200, 200, 255);
        const float inset = (max.x - min.x) * 0.22f;
        const ImVec2 frameMin(min.x + inset, min.y + inset);
        const ImVec2 frameMax(max.x - inset, max.y - inset);
        if (horizontal < 0 || vertical < 0)
        {
            pDrawList->AddRect(frameMin, frameMax, frameColor);
            pDrawList->AddLine(frameMin, frameMax, frameColor);
            return;
        }
        pDrawList->AddRect(frameMin, frameMax, frameColor);
        const float width = frameMax.x - frameMin.x;
        const float height = frameMax.y - frameMin.y;
        const SAnchorPresetAxis& horizontalAxis = A_HORIZONTAL_PRESETS[horizontal];
        const SAnchorPresetAxis& verticalAxis = A_VERTICAL_PRESETS[vertical];
        const float left = frameMin.x + width * horizontalAxis.m_Min;
        const float right = frameMin.x + width * horizontalAxis.m_Max;
        const float top = frameMin.y + height * (1.0f - verticalAxis.m_Max);
        const float bottom = frameMin.y + height * (1.0f - verticalAxis.m_Min);
        const float half = width * 0.18f;
        const ImVec2 innerMin(horizontal == 3 ? left + 2.0f : left - half, vertical == 3 ? top + 2.0f : top - half);
        const ImVec2 innerMax(horizontal == 3 ? right - 2.0f : right + half,
                              vertical == 3 ? bottom - 2.0f : bottom + half);
        pDrawList->AddRectFilled(innerMin, innerMax, rectColor);
        if (horizontal == 3)
        {
            pDrawList->AddLine(ImVec2(left, (top + bottom) * 0.5f), ImVec2(right, (top + bottom) * 0.5f), anchorColor,
                               1.5f);
        }
        if (vertical == 3)
        {
            pDrawList->AddLine(ImVec2((left + right) * 0.5f, top), ImVec2((left + right) * 0.5f, bottom), anchorColor,
                               1.5f);
        }
        if (horizontal != 3 && vertical != 3)
        {
            pDrawList->AddCircleFilled(ImVec2(left, top), 2.0f, anchorColor);
        }
    }

    Vec2 ResolveParentSize(const CScene& scene, int entityIndex)
    {
        quark::ui::CCanvasSystem& canvasSystem = quark::ui::CCanvasSystem::Get();
        const int canvasIndex = canvasSystem.FindCanvasForEntity(scene, entityIndex);
        const Vec2 canvasSize = canvasSystem.ResolveCanvasSize(scene, canvasIndex, { 0.0f, 0.0f });
        const int parentIndex = scene.FindEntityIndexById(scene.m_vEntities[entityIndex].m_ParentId);
        if (parentIndex < 0 || parentIndex == canvasIndex ||
            !scene.m_vEntities[parentIndex].GetRectTransformComponent())
        {
            return canvasSize;
        }
        const Rectangle parentRect = canvasSystem.ComputeElementCanvasRect(scene, parentIndex, canvasSize);
        return { parentRect.width, parentRect.height };
    }

    void ApplyAnchorPreset(CUiRectTransformComponent& rectTransform, int axis, const SAnchorPresetAxis& preset,
                           const Vec2& parentSize, bool setPivot, bool setPosition)
    {
        const Rectangle before = rectTransform.CalculateLocalRect(parentSize);
        const float parentLength = axis == 0 ? parentSize.x : parentSize.y;
        const float start = axis == 0 ? before.x : before.y;
        const float length = axis == 0 ? before.width : before.height;
        float& anchorMin = axis == 0 ? rectTransform.m_AnchorMin.x : rectTransform.m_AnchorMin.y;
        float& anchorMax = axis == 0 ? rectTransform.m_AnchorMax.x : rectTransform.m_AnchorMax.y;
        float& pivot = axis == 0 ? rectTransform.m_Pivot.x : rectTransform.m_Pivot.y;
        float& sizeDelta = axis == 0 ? rectTransform.m_Size.x : rectTransform.m_Size.y;
        float& anchoredPosition = axis == 0 ? rectTransform.m_AnchoredPosition.x : rectTransform.m_AnchoredPosition.y;
        anchorMin = preset.m_Min;
        anchorMax = preset.m_Max;
        if (setPivot)
        {
            pivot = preset.m_Min == preset.m_Max ? preset.m_Min : 0.5f;
        }
        const float anchorSpan = parentLength * (anchorMax - anchorMin);
        if (setPosition)
        {
            sizeDelta = anchorMin != anchorMax ? 0.0f : length;
            anchoredPosition = 0.0f;
            return;
        }
        sizeDelta = length - anchorSpan;
        anchoredPosition = start + length * pivot - (anchorMin * parentLength + anchorSpan * pivot);
    }

    bool DrawAnchorPresetButton(CEditor& editor, CUiRectTransformComponent& rectTransform, const Vec2& parentSize)
    {
        const int horizontal =
            FindAnchorPreset(A_HORIZONTAL_PRESETS, rectTransform.m_AnchorMin.x, rectTransform.m_AnchorMax.x);
        const int vertical =
            FindAnchorPreset(A_VERTICAL_PRESETS, rectTransform.m_AnchorMin.y, rectTransform.m_AnchorMax.y);
        const float buttonSize = ImGui::GetFrameHeight() * 2.0f + ImGui::GetStyle().ItemSpacing.y;
        const ImVec2 buttonMin = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##AnchorPresetButton", ImVec2(buttonSize, buttonSize)))
        {
            ImGui::OpenPopup("##AnchorPresetsPopup");
        }
        const ImVec2 buttonMax(buttonMin.x + buttonSize, buttonMin.y + buttonSize);
        ImDrawList* pDrawList = ImGui::GetWindowDrawList();
        pDrawList->AddRectFilled(buttonMin, buttonMax,
                                 ImGui::GetColorU32(ImGui::IsItemHovered() ? ImGuiCol_ButtonHovered : ImGuiCol_Button),
                                 3.0f);
        DrawAnchorPresetIcon(pDrawList, buttonMin, buttonMax, horizontal, vertical, ImGui::IsItemHovered());
        const auto drawAxisCaption = [&](const char* pCaption, const ImVec2& position)
        {
            pDrawList->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.75f, position,
                               ImGui::GetColorU32(ImGuiCol_TextDisabled), pCaption);
        };
        drawAxisCaption(horizontal >= 0 ? A_HORIZONTAL_PRESETS[horizontal].m_pName : "custom",
                        ImVec2(buttonMin.x + 2.0f, buttonMin.y - ImGui::GetFontSize() * 0.75f));

        bool changed = false;
        if (ImGui::BeginPopup("##AnchorPresetsPopup"))
        {
            const ImGuiIO& io = ImGui::GetIO();
            ImGui::TextUnformatted(lang.Word("anchor_presets"));
            ImGui::TextDisabled("%s", lang.Word("shift_also_set_pivot_alt_also_set_positi"));
            ImGui::Separator();
            const float cellSize = 44.0f;
            const float captionWidth = 52.0f;
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            ImDrawList* pPopupDrawList = ImGui::GetWindowDrawList();
            const ImU32 captionColor = ImGui::GetColorU32(ImGuiCol_TextDisabled);
            for (int column = 0; column < 4; ++column)
            {
                pPopupDrawList->AddText(ImVec2(origin.x + captionWidth + column * cellSize + 4.0f, origin.y),
                                        captionColor, A_HORIZONTAL_PRESETS[column].m_pName);
            }
            const float gridTop = origin.y + ImGui::GetTextLineHeightWithSpacing();
            for (int row = 0; row < 4; ++row)
            {
                pPopupDrawList->AddText(ImVec2(origin.x, gridTop + row * cellSize + cellSize * 0.35f), captionColor,
                                        A_VERTICAL_PRESETS[row].m_pName);
                for (int column = 0; column < 4; ++column)
                {
                    const ImVec2 cellMin(origin.x + captionWidth + column * cellSize, gridTop + row * cellSize);
                    ImGui::SetCursorScreenPos(cellMin);
                    ImGui::PushID(row * 4 + column);
                    const bool clicked = ImGui::InvisibleButton("##preset", ImVec2(cellSize - 4.0f, cellSize - 4.0f));
                    const bool hovered = ImGui::IsItemHovered();
                    ImGui::PopID();
                    const ImVec2 cellMax(cellMin.x + cellSize - 4.0f, cellMin.y + cellSize - 4.0f);
                    const bool current = row == vertical && column == horizontal;
                    pPopupDrawList->AddRectFilled(cellMin, cellMax,
                                                  ImGui::GetColorU32(hovered       ? ImGuiCol_ButtonHovered
                                                                         : current ? ImGuiCol_ButtonActive
                                                                                   : ImGuiCol_FrameBg),
                                                  3.0f);
                    DrawAnchorPresetIcon(pPopupDrawList, cellMin, cellMax, column, row, hovered || current);
                    if (clicked)
                    {
                        editor.SaveState();
                        ApplyAnchorPreset(rectTransform, 0, A_HORIZONTAL_PRESETS[column], parentSize, io.KeyShift,
                                          io.KeyAlt);
                        ApplyAnchorPreset(rectTransform, 1, A_VERTICAL_PRESETS[row], parentSize, io.KeyShift,
                                          io.KeyAlt);
                        changed = true;
                        ImGui::CloseCurrentPopup();
                    }
                }
            }
            ImGui::SetCursorScreenPos(ImVec2(origin.x, gridTop + cellSize * 4.0f));
            ImGui::Dummy(ImVec2(captionWidth + cellSize * 4.0f, 0.0f));
            ImGui::EndPopup();
        }
        return changed;
    }

    bool DrawLabeledFloatColumn(CEditor& editor, const char* pLabel, float& value, float width)
    {
        ImGui::BeginGroup();
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", pLabel);
        ImGui::SetNextItemWidth(width);
        ImGui::PushID(pLabel);
        float edited = value;
        const bool changed = ImGui::DragFloat("##value", &edited, 0.5f, 0.0f, 0.0f, "%g");
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
        ImGui::PopID();
        ImGui::EndGroup();
        if (changed)
        {
            value = edited;
        }
        return changed;
    }

    bool HasComponentType(const CEntity& entity, EComponentType type)
    {
        const CComponentManager* pComponents = entity.GetComponents();
        return pComponents && pComponents->HasComponentOfType(type);
    }

    void AssignSelfTargetGraphic(CEntity& entity, SUiSelectable& selectable)
    {
        if (selectable.m_TargetGraphicId < 0 && entity.GetImageComponent())
        {
            selectable.m_TargetGraphicId = entity.m_Id;
        }
    }

    void DrawRectTransformFields(CEditor& editor, CEntity& entity, CUiRectTransformComponent* pRectTransform)
    {
        const int entityIndex = static_cast<int>(&entity - editor.m_Scene.m_vEntities.data());
        const Vec2 parentSize = ResolveParentSize(editor.m_Scene, entityIndex);
        bool changed = false;

        const bool stretchX = pRectTransform->m_AnchorMin.x != pRectTransform->m_AnchorMax.x;
        const bool stretchY = pRectTransform->m_AnchorMin.y != pRectTransform->m_AnchorMax.y;
        ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.75f));
        changed |= DrawAnchorPresetButton(editor, *pRectTransform, parentSize);
        ImGui::SameLine();
        const float columnWidth = -FLT_MIN;
        if (!ImGui::BeginTable("##RectFields", 3, ImGuiTableFlags_SizingStretchSame))
        {
            return;
        }
        Vec2 offsetMin = pRectTransform->GetOffsetMin();
        Vec2 offsetMax = pRectTransform->GetOffsetMax();
        ImGui::TableNextColumn();
        if (stretchX)
        {
            float left = offsetMin.x;
            if (DrawLabeledFloatColumn(editor, lang.Word("left"), left, columnWidth))
            {
                pRectTransform->SetOffsetMin({ left, offsetMin.y });
                changed = true;
            }
        }
        else
        {
            float positionX = pRectTransform->m_AnchoredPosition.x;
            if (DrawLabeledFloatColumn(editor, lang.Word("pos_x"), positionX, columnWidth))
            {
                pRectTransform->m_AnchoredPosition.x = positionX;
                changed = true;
            }
        }
        offsetMin = pRectTransform->GetOffsetMin();
        offsetMax = pRectTransform->GetOffsetMax();
        ImGui::TableNextColumn();
        if (stretchY)
        {
            float top = -offsetMax.y;
            if (DrawLabeledFloatColumn(editor, lang.Word("top"), top, columnWidth))
            {
                pRectTransform->SetOffsetMax({ offsetMax.x, -top });
                changed = true;
            }
        }
        else
        {
            float positionY = pRectTransform->m_AnchoredPosition.y;
            if (DrawLabeledFloatColumn(editor, lang.Word("pos_y"), positionY, columnWidth))
            {
                pRectTransform->m_AnchoredPosition.y = positionY;
                changed = true;
            }
        }
        ImGui::TableNextColumn();
        changed |= DrawLabeledFloatColumn(editor, lang.Word("pos_z"), pRectTransform->m_PositionZ, columnWidth);
        offsetMin = pRectTransform->GetOffsetMin();
        offsetMax = pRectTransform->GetOffsetMax();
        ImGui::TableNextColumn();
        if (stretchX)
        {
            float right = -offsetMax.x;
            if (DrawLabeledFloatColumn(editor, lang.Word("right"), right, columnWidth))
            {
                pRectTransform->SetOffsetMax({ -right, offsetMax.y });
                changed = true;
            }
        }
        else
        {
            float width = pRectTransform->m_Size.x;
            if (DrawLabeledFloatColumn(editor, lang.Word("width"), width, columnWidth))
            {
                pRectTransform->m_Size.x = width;
                changed = true;
            }
        }
        offsetMin = pRectTransform->GetOffsetMin();
        ImGui::TableNextColumn();
        if (stretchY)
        {
            float bottom = offsetMin.y;
            if (DrawLabeledFloatColumn(editor, lang.Word("bottom"), bottom, columnWidth))
            {
                pRectTransform->SetOffsetMin({ offsetMin.x, bottom });
                changed = true;
            }
        }
        else
        {
            float height = pRectTransform->m_Size.y;
            if (DrawLabeledFloatColumn(editor, lang.Word("height"), height, columnWidth))
            {
                pRectTransform->m_Size.y = height;
                changed = true;
            }
        }
        ImGui::EndTable();

        SPropertyGrid grid{ &editor, &entity };
        if (ImGui::TreeNodeEx(lang.Word("anchors"), ImGuiTreeNodeFlags_SpanAvailWidth))
        {
            if (BeginPropertyGrid("##RectAnchors"))
            {
                Vec2 anchorMin = pRectTransform->m_AnchorMin;
                Vec2 anchorMax = pRectTransform->m_AnchorMax;
                const bool minChanged = PropertyVec2(grid, lang.Word("min"), anchorMin, 0.01f);
                const bool maxChanged = PropertyVec2(grid, lang.Word("max"), anchorMax, 0.01f);
                if (minChanged || maxChanged)
                {
                    ApplyAnchorPreset(*pRectTransform, 0,
                                      { "", std::clamp(anchorMin.x, 0.0f, 1.0f), std::clamp(anchorMax.x, 0.0f, 1.0f) },
                                      parentSize, false, false);
                    ApplyAnchorPreset(*pRectTransform, 1,
                                      { "", std::clamp(anchorMin.y, 0.0f, 1.0f), std::clamp(anchorMax.y, 0.0f, 1.0f) },
                                      parentSize, false, false);
                }
                ImGui::EndTable();
            }
            ImGui::TreePop();
        }
        if (BeginPropertyGrid("##RectProperties"))
        {
            Vec2 pivot = pRectTransform->m_Pivot;
            if (PropertyVec2(grid, lang.Word("pivot"), pivot, 0.01f))
            {
                const Rectangle before = pRectTransform->CalculateLocalRect(parentSize);
                pRectTransform->m_Pivot = pivot;
                const Rectangle after = pRectTransform->CalculateLocalRect(parentSize);
                pRectTransform->m_AnchoredPosition.x += before.x - after.x;
                pRectTransform->m_AnchoredPosition.y += before.y - after.y;
            }
            PropertySpacer();
            Vec3 rotation = { pRectTransform->m_RotationX, pRectTransform->m_RotationY, pRectTransform->m_Rotation2D };
            if (PropertyVec3(grid, lang.Word("rotation"), rotation, 0.5f))
            {
                pRectTransform->m_RotationX = rotation.x;
                pRectTransform->m_RotationY = rotation.y;
                pRectTransform->m_Rotation2D = rotation.z;
            }
            Vec3 scale = { pRectTransform->m_Scale2D.x, pRectTransform->m_Scale2D.y, pRectTransform->m_ScaleZ };
            if (PropertyVec3(grid, lang.Word("scale"), scale, 0.01f))
            {
                pRectTransform->m_Scale2D = { scale.x, scale.y };
                pRectTransform->m_ScaleZ = scale.z;
            }
            ImGui::EndTable();
        }
        if (changed || grid.m_Changed)
        {
            editor.m_SceneDirty = true;
        }
    }
} // anonymous

void CComponentUIHelper::DrawUiRectTransformComponent(CEditor& editor, CEntity& entity,
                                                      CUiRectTransformComponent* pRectTransform)
{
    if (!pRectTransform)
    {
        return;
    }
    const CCanvasComponent* pCanvas = entity.GetCanvasComponent();
    const bool drivenByCanvas = pCanvas && pCanvas->m_RenderMode != ECanvasRenderMode::WORLD_SPACE;
    if (drivenByCanvas)
    {
        ImGui::TextDisabled("%s", lang.Word("some_values_driven_by_canvas"));
        ImGui::BeginDisabled();
    }
    DrawRectTransformFields(editor, entity, pRectTransform);
    if (drivenByCanvas)
    {
        ImGui::EndDisabled();
    }
}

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
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawCanvasComponent(CEditor& editor, CEntity& entity, CCanvasComponent* pCanvas)
{
    if (!pCanvas || !BeginPropertyGrid("##Canvas"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const char* const apRenderModes[] = { lang.Word("screen_space_overlay"), lang.Word("screen_space_camera"),
                                          lang.Word("world_space") };
    PropertyEnum(grid, lang.Word("render_mode"), pCanvas->m_RenderMode, apRenderModes, IM_ARRAYSIZE(apRenderModes));
    const TEntityFilter fnCameraFilter = [](const CEntity& candidate)
    {
        return candidate.GetCameraComponent() != nullptr;
    };
    const char* const apShaderChannels[] = { "Nothing", "TexCoord1", "TexCoord2", "TexCoord3", "Normal", "Tangent" };
    switch (pCanvas->m_RenderMode)
    {
        case ECanvasRenderMode::SCREEN_SPACE_OVERLAY:
            PropertyCheckbox(grid, lang.Word("pixel_perfect"), pCanvas->m_PixelPerfect);
            PropertyInt(grid, lang.Word("sort_order"), pCanvas->m_SortingOrder, 0, 0);
            PropertyInt(grid, lang.Word("target_display"), pCanvas->m_TargetDisplay, 0, 7);
            break;
        case ECanvasRenderMode::SCREEN_SPACE_CAMERA:
            PropertyCheckbox(grid, lang.Word("pixel_perfect"), pCanvas->m_PixelPerfect);
            PropertyEntityReference(grid, lang.Word("render_camera"), pCanvas->m_RenderCameraEntityId, "Camera",
                                    fnCameraFilter);
            if (pCanvas->m_RenderCameraEntityId >= 0)
            {
                PropertyFloat(grid, lang.Word("plane_distance"), pCanvas->m_PlaneDistance, 0.5f, 0.01f, 100000.0f);
                PropertyText(grid, lang.Word("sorting_layer"), pCanvas->m_SortingLayer);
                PropertyInt(grid, lang.Word("order_in_layer"), pCanvas->m_SortingOrder, 0, 0);
            }
            break;
        case ECanvasRenderMode::WORLD_SPACE:
            PropertyEntityReference(grid, lang.Word("event_camera"), pCanvas->m_EventCameraEntityId, "Camera",
                                    fnCameraFilter);
            PropertyText(grid, lang.Word("sorting_layer"), pCanvas->m_SortingLayer);
            PropertyInt(grid, lang.Word("order_in_layer"), pCanvas->m_SortingOrder, 0, 0);
            break;
    }
    int channel = std::clamp(pCanvas->m_AdditionalShaderChannels, 0, IM_ARRAYSIZE(apShaderChannels) - 1);
    PropertyEnum(grid, lang.Word("additional_shader_channels"), channel, apShaderChannels,
                 IM_ARRAYSIZE(apShaderChannels));
    pCanvas->m_AdditionalShaderChannels = channel;
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        pCanvas->m_CanvasDirty = true;
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawCanvasScalerComponent(CEditor& editor, CEntity& entity, CCanvasScalerComponent* pScaler)
{
    if (!pScaler || !BeginPropertyGrid("##CanvasScaler"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const CCanvasComponent* pCanvas = entity.GetCanvasComponent();
    const bool worldSpace = pCanvas && pCanvas->m_RenderMode == ECanvasRenderMode::WORLD_SPACE;
    if (worldSpace)
    {
        PropertyFloat(grid, lang.Word("dynamic_pixels_per_unit"), pScaler->m_DynamicPixelsPerUnit, 0.05f, 0.01f,
                      1000.0f);
        PropertyFloat(grid, lang.Word("reference_pixels_per_unit"), pScaler->m_ReferencePixelsPerUnit, 1.0f, 0.01f,
                      100000.0f);
        ImGui::EndTable();
        if (grid.m_Changed)
        {
            editor.m_SceneDirty = true;
        }
        return;
    }
    const char* const apScaleModes[] = { lang.Word("constant_pixel_size"), lang.Word("scale_with_screen_size"),
                                         lang.Word("constant_physical_size") };
    PropertyEnum(grid, lang.Word("ui_scale_mode"), pScaler->m_ScaleMode, apScaleModes, IM_ARRAYSIZE(apScaleModes));
    switch (pScaler->m_ScaleMode)
    {
        case ECanvasScaleMode::CONSTANT_PIXEL_SIZE:
            PropertyFloat(grid, lang.Word("scale_factor"), pScaler->m_ScaleFactor, 0.01f, 0.01f, 100.0f);
            break;
        case ECanvasScaleMode::SCALE_WITH_SCREEN_SIZE:
        {
            PropertyVec2(grid, lang.Word("reference_resolution"), pScaler->m_ReferenceResolution, 1.0f);
            pScaler->m_ReferenceResolution.x = std::max(1.0f, pScaler->m_ReferenceResolution.x);
            pScaler->m_ReferenceResolution.y = std::max(1.0f, pScaler->m_ReferenceResolution.y);
            const char* const apMatchModes[] = { lang.Word("match_width_or_height"), lang.Word("expand"),
                                                 lang.Word("shrink") };
            PropertyEnum(grid, lang.Word("screen_match_mode"), pScaler->m_ScreenMatchMode, apMatchModes,
                         IM_ARRAYSIZE(apMatchModes));
            if (pScaler->m_ScreenMatchMode == ECanvasScreenMatchMode::MATCH_WIDTH_OR_HEIGHT)
            {
                PropertySlider(grid, lang.Word("match"), pScaler->m_MatchWidthOrHeight, 0.0f, 1.0f, 1);
                PropertyLabel("", 1);
                const float captionStart = ImGui::GetCursorPosX();
                const float captionWidth = ImGui::GetContentRegionAvail().x;
                ImGui::TextDisabled("%s", lang.Word("width"));
                ImGui::SameLine(captionStart + std::max(0.0f, captionWidth - ImGui::CalcTextSize("Height").x));
                ImGui::TextDisabled("%s", lang.Word("height"));
            }
            break;
        }
        case ECanvasScaleMode::CONSTANT_PHYSICAL_SIZE:
        {
            const char* const apUnits[] = { lang.Word("centimeters"), lang.Word("millimeters"), lang.Word("inches"),
                                            lang.Word("points"), lang.Word("picas") };
            PropertyEnum(grid, lang.Word("physical_unit"), pScaler->m_PhysicalUnit, apUnits, IM_ARRAYSIZE(apUnits));
            PropertyFloat(grid, lang.Word("fallback_screen_dpi"), pScaler->m_FallbackScreenDpi, 1.0f, 1.0f, 10000.0f);
            PropertyFloat(grid, lang.Word("default_sprite_dpi"), pScaler->m_DefaultSpriteDpi, 1.0f, 1.0f, 10000.0f);
            break;
        }
    }
    PropertyFloat(grid, lang.Word("reference_pixels_per_unit"), pScaler->m_ReferencePixelsPerUnit, 1.0f, 0.01f,
                  100000.0f);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawGraphicRaycasterComponent(CEditor& editor, CEntity& entity,
                                                       CGraphicRaycasterComponent* pRaycaster)
{
    if (!pRaycaster || !BeginPropertyGrid("##GraphicRaycaster"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyCheckbox(grid, lang.Word("ignore_reversed_graphics"), pRaycaster->m_IgnoreReversedGraphics);
    const char* const apBlocking[] = { lang.Word("none"), lang.Word("two_d"), lang.Word("three_d"), lang.Word("all") };
    PropertyEnum(grid, lang.Word("blocking_objects"), pRaycaster->m_BlockingObjects, apBlocking,
                 IM_ARRAYSIZE(apBlocking));
    const char* const apMask[] = { lang.Word("nothing"), lang.Word("everything") };
    int maskIndex = pRaycaster->m_BlockingMask == 0 ? 0 : 1;
    if (PropertyEnum(grid, lang.Word("blocking_mask"), maskIndex, apMask, IM_ARRAYSIZE(apMask)))
    {
        pRaycaster->m_BlockingMask = maskIndex == 0 ? 0 : -1;
    }
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawImageComponent(CEditor& editor, CEntity& entity, CImageComponent* pImage)
{
    if (!pImage || !BeginPropertyGrid("##Image"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertySprite(grid, lang.Word("source_image"), pImage->m_SourceTexture);
    PropertyColor(grid, lang.Word("color"), pImage->m_Color);
    DrawMaterialRow(grid, pImage->m_Material);
    PropertyCheckbox(grid, lang.Word("raycast_target"), pImage->m_RaycastTarget);
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("%s", lang.Word("left_bottom_right_top"));
    }
    PropertyLabel(lang.Word("raycast_padding"), 0);
    ImGui::PushID("RaycastPadding");
    float aPadding[4] = { pImage->m_aRaycastPadding[0], pImage->m_aRaycastPadding[1], pImage->m_aRaycastPadding[2],
                          pImage->m_aRaycastPadding[3] };
    if (ImGui::DragFloat4("##padding", aPadding, 0.5f, 0.0f, 0.0f, "%g"))
    {
        std::copy(std::begin(aPadding), std::end(aPadding), pImage->m_aRaycastPadding.begin());
        grid.m_Changed = true;
    }
    TrackActivation(grid);
    ImGui::PopID();
    PropertyCheckbox(grid, lang.Word("maskable"), pImage->m_Maskable);

    if (!pImage->m_SourceTexture.empty())
    {
        const char* const apImageTypes[] = { lang.Word("simple"), lang.Word("sliced"), lang.Word("tiled"),
                                             lang.Word("filled") };
        PropertyEnum(grid, lang.Word("image_type"), pImage->m_ImageType, apImageTypes, IM_ARRAYSIZE(apImageTypes));
        switch (pImage->m_ImageType)
        {
            case EUiImageType::SIMPLE:
                PropertyCheckbox(grid, lang.Word("use_sprite_mesh"), pImage->m_UseSpriteMesh, 1);
                PropertyCheckbox(grid, lang.Word("preserve_aspect"), pImage->m_PreserveAspect, 1);
                break;
            case EUiImageType::SLICED:
            case EUiImageType::TILED:
            {
                PropertyCheckbox(grid, lang.Word("fill_center"), pImage->m_FillCenter, 1);
                PropertyFloat(grid, lang.Word("pixels_per_unit_multiplier"), pImage->m_PixelsPerUnitMultiplier, 0.01f,
                              0.01f, 1000.0f, 1);
                PropertyLabel(lang.Word("border_l_b_r_t"), 1);
                ImGui::PushID("Border");
                float aBorder[4] = { pImage->m_aBorder[0], pImage->m_aBorder[1], pImage->m_aBorder[2],
                                     pImage->m_aBorder[3] };
                if (ImGui::DragFloat4("##border", aBorder, 0.5f, 0.0f, 4096.0f, "%g"))
                {
                    for (int i = 0; i < 4; ++i)
                    {
                        pImage->m_aBorder[i] = std::max(0.0f, aBorder[i]);
                    }
                    grid.m_Changed = true;
                }
                TrackActivation(grid);
                ImGui::PopID();
                break;
            }
            case EUiImageType::FILLED:
            {
                const char* const apFillMethods[] = { lang.Word("horizontal"), lang.Word("vertical"),
                                                      lang.Word("radial_90"), lang.Word("radial_180"),
                                                      lang.Word("radial_360") };
                if (PropertyEnum(grid, lang.Word("fill_method"), pImage->m_FillMethod, apFillMethods,
                                 IM_ARRAYSIZE(apFillMethods), 1))
                {
                    pImage->m_FillOrigin = 0;
                }
                const char* const apHorizontalOrigins[] = { lang.Word("left"), lang.Word("right") };
                const char* const apVerticalOrigins[] = { lang.Word("bottom"), lang.Word("top") };
                const char* const apRadial90Origins[] = { lang.Word("bottom_left"), lang.Word("top_left"),
                                                          lang.Word("top_right"), lang.Word("bottom_right") };
                const char* const apRadial180Origins[] = { lang.Word("bottom"), lang.Word("left"), lang.Word("top"),
                                                           lang.Word("right") };
                const char* const apRadial360Origins[] = { lang.Word("bottom"), lang.Word("right"), lang.Word("top"),
                                                           lang.Word("left") };
                const char* const* apOrigins = apRadial360Origins;
                int originCount = 4;
                switch (pImage->m_FillMethod)
                {
                    case EUiFillMethod::HORIZONTAL:
                        apOrigins = apHorizontalOrigins;
                        originCount = 2;
                        break;
                    case EUiFillMethod::VERTICAL:
                        apOrigins = apVerticalOrigins;
                        originCount = 2;
                        break;
                    case EUiFillMethod::RADIAL_90:
                        apOrigins = apRadial90Origins;
                        break;
                    case EUiFillMethod::RADIAL_180:
                        apOrigins = apRadial180Origins;
                        break;
                    case EUiFillMethod::RADIAL_360:
                        break;
                }
                PropertyEnum(grid, lang.Word("fill_origin"), pImage->m_FillOrigin, apOrigins, originCount, 1);
                PropertySlider(grid, lang.Word("fill_amount"), pImage->m_FillAmount, 0.0f, 1.0f, 1);
                if (pImage->m_FillMethod != EUiFillMethod::HORIZONTAL &&
                    pImage->m_FillMethod != EUiFillMethod::VERTICAL)
                {
                    PropertyCheckbox(grid, lang.Word("clockwise"), pImage->m_FillClockwise, 1);
                }
                PropertyCheckbox(grid, lang.Word("preserve_aspect"), pImage->m_PreserveAspect, 1);
                break;
            }
        }
    }
    ImGui::EndTable();

    if (!pImage->m_SourceTexture.empty() && pImage->m_ImageType == EUiImageType::SIMPLE)
    {
        const float buttonWidth =
            ImGui::CalcTextSize(lang.Word("set_native_size")).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - buttonWidth);
        const bool hasTexture = pImage->m_TextureLoaded && pImage->m_RuntimeTexture.width > 0;
        ImGui::BeginDisabled(!hasTexture);
        if (ImGui::Button(lang.Word("set_native_size")))
        {
            if (auto* pRect = entity.GetRectTransformComponent())
            {
                editor.SaveState();
                pRect->m_AnchorMax = pRect->m_AnchorMin;
                pRect->m_Size = { static_cast<float>(pImage->m_RuntimeTexture.width),
                                  static_cast<float>(pImage->m_RuntimeTexture.height) };
                grid.m_Changed = true;
            }
        }
        ImGui::EndDisabled();
    }
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawPanelComponent(CEditor& editor, CEntity& entity, CPanelComponent* pPanel)
{
    if (!pPanel || !BeginPropertyGrid("##Panel"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertySprite(grid, lang.Word("source_image"), pPanel->m_BackgroundImage);
    PropertyColor(grid, lang.Word("color"), pPanel->m_BackgroundColor);
    PropertyCheckbox(grid, lang.Word("raycast_target"), pPanel->m_RaycastTarget);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawUiTextComponent(CEditor& editor, CEntity& entity, CTextComponent* pText)
{
    if (!pText)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    ImGui::TextUnformatted(lang.Word("text"));
    char aText[4096] = {};
    std::snprintf(aText, sizeof(aText), "%s", pText->m_Text.c_str());
    if (ImGui::InputTextMultiline("##Text", aText, sizeof(aText), ImVec2(-FLT_MIN, 82.0f)))
    {
        pText->m_Text = aText;
        grid.m_Changed = true;
    }
    TrackActivation(grid);

    ImGui::Spacing();
    ImGui::TextUnformatted(lang.Word("character"));
    if (BeginPropertyGrid("##TextCharacter"))
    {
        DrawFontRow(grid, pText->m_Font);
        const char* const apFontStyles[] = { lang.Word("normal"), lang.Word("bold"), lang.Word("italic"),
                                             lang.Word("bold_and_italic") };
        PropertyEnum(grid, lang.Word("font_style"), pText->m_FontStyle, apFontStyles, IM_ARRAYSIZE(apFontStyles));
        PropertyFloat(grid, lang.Word("font_size"), pText->m_FontSize, 0.2f, 1.0f, 512.0f);
        PropertyFloat(grid, lang.Word("line_spacing"), pText->m_LineSpacing, 0.01f, 0.0f, 10.0f);
        PropertyCheckbox(grid, lang.Word("rich_text"), pText->m_RichText);
        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::TextUnformatted(lang.Word("paragraph"));
    if (BeginPropertyGrid("##TextParagraph"))
    {
        PropertyLabel(lang.Word("alignment"), 0);
        ImGui::PushID("Alignment");
        const char* const apHorizontalIcons[] = { "L", "C", "R" };
        const char* const apVerticalIcons[] = { "T", "M", "B" };
        const auto alignmentButton = [&](const char* pIcon, bool active) -> bool
        {
            if (active)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            }
            const bool clicked = ImGui::Button(pIcon, ImVec2(ImGui::GetFrameHeight(), 0.0f));
            if (active)
            {
                ImGui::PopStyleColor();
            }
            return clicked && !active;
        };
        for (int i = 0; i < 3; ++i)
        {
            ImGui::PushID(i);
            if (alignmentButton(apHorizontalIcons[i], static_cast<int>(pText->m_HorizontalAlignment) == i))
            {
                editor.SaveState();
                pText->m_HorizontalAlignment = static_cast<EUiTextAlignment>(i);
                grid.m_Changed = true;
            }
            ImGui::PopID();
            ImGui::SameLine(0.0f, 2.0f);
        }
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 2.0f);
        for (int i = 0; i < 3; ++i)
        {
            ImGui::PushID(10 + i);
            if (alignmentButton(apVerticalIcons[i], static_cast<int>(pText->m_VerticalAlignment) == i))
            {
                editor.SaveState();
                pText->m_VerticalAlignment = static_cast<EUiTextVerticalAlignment>(i);
                grid.m_Changed = true;
            }
            ImGui::PopID();
            if (i < 2)
            {
                ImGui::SameLine(0.0f, 2.0f);
            }
        }
        ImGui::PopID();
        PropertyCheckbox(grid, lang.Word("align_by_geometry"), pText->m_AlignByGeometry);
        const char* const apHorizontalOverflow[] = { lang.Word("wrap"), lang.Word("overflow") };
        const char* const apVerticalOverflow[] = { lang.Word("truncate"), lang.Word("overflow") };
        int horizontalOverflow = pText->m_HorizontalOverflow == EUiTextOverflow::WRAP ? 0 : 1;
        if (PropertyEnum(grid, lang.Word("horizontal_overflow"), horizontalOverflow, apHorizontalOverflow,
                         IM_ARRAYSIZE(apHorizontalOverflow)))
        {
            pText->m_HorizontalOverflow = horizontalOverflow == 0 ? EUiTextOverflow::WRAP : EUiTextOverflow::TRUNCATE;
        }
        int verticalOverflow = pText->m_VerticalOverflow == EUiTextOverflow::TRUNCATE ? 0 : 1;
        if (PropertyEnum(grid, lang.Word("vertical_overflow"), verticalOverflow, apVerticalOverflow,
                         IM_ARRAYSIZE(apVerticalOverflow)))
        {
            pText->m_VerticalOverflow = verticalOverflow == 0 ? EUiTextOverflow::TRUNCATE : EUiTextOverflow::WRAP;
        }
        PropertyCheckbox(grid, lang.Word("best_fit"), pText->m_BestFit);
        if (pText->m_BestFit)
        {
            PropertyInt(grid, lang.Word("min_size"), pText->m_BestFitMinSize, 0, 300, 1);
            PropertyInt(grid, lang.Word("max_size"), pText->m_BestFitMaxSize, 1, 300, 1);
            pText->m_BestFitMaxSize = std::max(pText->m_BestFitMaxSize, pText->m_BestFitMinSize);
        }
        PropertySpacer();
        PropertyColor(grid, lang.Word("color"), pText->m_Color);
        DrawMaterialRow(grid, pText->m_Material);
        PropertyCheckbox(grid, lang.Word("raycast_target"), pText->m_RaycastTarget);
        PropertyCheckbox(grid, lang.Word("maskable"), pText->m_Maskable);
        ImGui::EndTable();
    }
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawButtonComponent(CEditor& editor, CEntity& entity, CButtonComponent* pButton)
{
    if (!pButton)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    if (BeginPropertyGrid("##Button"))
    {
        DrawSelectableProperties(grid, pButton->m_Selectable);
        ImGui::EndTable();
    }
    DrawPersistentCalls(grid, lang.Word("on_click"), pButton->m_vOnClick);
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawSliderComponent(CEditor& editor, CEntity& entity, CSliderComponent* pSlider)
{
    if (!pSlider)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    if (BeginPropertyGrid("##Slider"))
    {
        DrawSelectableProperties(grid, pSlider->m_Selectable);
        PropertySpacer();
        const TEntityFilter fnRectFilter = [](const CEntity& candidate)
        {
            return candidate.GetRectTransformComponent() != nullptr;
        };
        PropertyEntityReference(grid, lang.Word("fill_rect"), pSlider->m_FillRectId, "Rect Transform", fnRectFilter);
        PropertyEntityReference(grid, lang.Word("handle_rect"), pSlider->m_HandleRectId, "Rect Transform",
                                fnRectFilter);
        PropertySpacer();
        const char* const apDirections[] = { lang.Word("left_to_right"), lang.Word("right_to_left"),
                                             lang.Word("bottom_to_top"), lang.Word("top_to_bottom") };
        PropertyEnum(grid, lang.Word("direction"), pSlider->m_Direction, apDirections, IM_ARRAYSIZE(apDirections));
        float minValue = pSlider->m_MinValue;
        float maxValue = pSlider->m_MaxValue;
        const bool minChanged = PropertyFloat(grid, lang.Word("min_value"), minValue, 0.01f, 0.0f, 0.0f);
        const bool maxChanged = PropertyFloat(grid, lang.Word("max_value"), maxValue, 0.01f, 0.0f, 0.0f);
        if (minChanged || maxChanged)
        {
            pSlider->m_MinValue = pSlider->m_WholeNumbers ? std::round(minValue) : minValue;
            pSlider->m_MaxValue = pSlider->m_WholeNumbers ? std::round(maxValue) : maxValue;
            pSlider->m_Value = pSlider->ClampValue(pSlider->m_Value);
        }
        if (PropertyCheckbox(grid, lang.Word("whole_numbers"), pSlider->m_WholeNumbers))
        {
            pSlider->m_Value = pSlider->ClampValue(pSlider->m_Value);
        }
        float value = pSlider->m_Value;
        if (PropertySlider(grid, lang.Word("value"), value, std::min(pSlider->m_MinValue, pSlider->m_MaxValue),
                           std::max(pSlider->m_MinValue, pSlider->m_MaxValue)))
        {
            pSlider->m_Value = pSlider->ClampValue(value);
        }
        ImGui::EndTable();
    }
    DrawPersistentCalls(grid, lang.Word("on_value_changed_single"), pSlider->m_vOnValueChanged);
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawToggleComponent(CEditor& editor, CEntity& entity, CToggleComponent* pToggle)
{
    if (!pToggle)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    if (BeginPropertyGrid("##Toggle"))
    {
        DrawSelectableProperties(grid, pToggle->m_Selectable);
        PropertySpacer();
        PropertyCheckbox(grid, lang.Word("is_on"), pToggle->m_IsOn);
        const char* const apToggleTransitions[] = { lang.Word("none"), lang.Word("fade") };
        PropertyEnum(grid, lang.Word("toggle_transition"), pToggle->m_ToggleTransition, apToggleTransitions,
                     IM_ARRAYSIZE(apToggleTransitions));
        PropertyEntityReference(grid, lang.Word("graphic"), pToggle->m_GraphicId, "Graphic", IsGraphicEntity, 0,
                                GraphicTypeLabel);
        const TEntityFilter fnGroupFilter = [](const CEntity& candidate)
        {
            return HasComponentType(candidate, COMPONENT_TOGGLE_GROUP);
        };
        PropertyEntityReference(grid, lang.Word("group"), pToggle->m_GroupId, "Toggle Group", fnGroupFilter);
        ImGui::EndTable();
    }
    DrawPersistentCalls(grid, lang.Word("on_value_changed_boolean"), pToggle->m_vOnValueChanged);
    if (grid.m_Changed)
    {
        pToggle->m_GraphicStateApplied = false;
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawToggleGroupComponent(CEditor& editor, CEntity& entity, CToggleGroupComponent* pGroup)
{
    if (!pGroup || !BeginPropertyGrid("##ToggleGroup"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyCheckbox(grid, lang.Word("allow_switch_off"), pGroup->m_AllowSwitchOff);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawProgressBarComponent(CEditor& editor, CEntity& entity, CProgressBarComponent* pProgressBar)
{
    if (!pProgressBar || !BeginPropertyGrid("##ProgressBar"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const char* const apDirections[] = { lang.Word("left_to_right"), lang.Word("right_to_left"),
                                         lang.Word("bottom_to_top"), lang.Word("top_to_bottom") };
    PropertyEnum(grid, lang.Word("direction"), pProgressBar->m_Direction, apDirections, IM_ARRAYSIZE(apDirections));
    PropertyFloat(grid, lang.Word("min_value"), pProgressBar->m_MinValue, 0.01f, 0.0f, 0.0f);
    PropertyFloat(grid, lang.Word("max_value"), pProgressBar->m_MaxValue, 0.01f, 0.0f, 0.0f);
    PropertySlider(grid, lang.Word("value"), pProgressBar->m_Value,
                   std::min(pProgressBar->m_MinValue, pProgressBar->m_MaxValue),
                   std::max(pProgressBar->m_MinValue, pProgressBar->m_MaxValue));
    PropertySpacer();
    PropertyColor(grid, lang.Word("background_color"), pProgressBar->m_BackgroundColor);
    PropertyColor(grid, lang.Word("fill_color"), pProgressBar->m_FillColor);
    PropertyColor(grid, lang.Word("border_color"), pProgressBar->m_BorderColor);
    PropertyCheckbox(grid, lang.Word("show_percentage"), pProgressBar->m_ShowPercentageText);
    if (pProgressBar->m_ShowPercentageText)
    {
        PropertyColor(grid, lang.Word("text_color"), pProgressBar->m_TextColor, 1);
    }
    PropertyCheckbox(grid, lang.Word("raycast_target"), pProgressBar->m_RaycastTarget);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawScrollViewComponent(CEditor& editor, CEntity& entity, CScrollViewComponent* pScrollView)
{
    if (!pScrollView || !BeginPropertyGrid("##ScrollView"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const TEntityFilter fnRectFilter = [](const CEntity& candidate)
    {
        return candidate.GetRectTransformComponent() != nullptr;
    };
    PropertyEntityReference(grid, lang.Word("content"), pScrollView->m_ContentEntityId, "Rect Transform", fnRectFilter);
    PropertyCheckbox(grid, lang.Word("horizontal"), pScrollView->m_Horizontal);
    PropertyCheckbox(grid, lang.Word("vertical"), pScrollView->m_Vertical);
    const char* const apMovementTypes[] = { lang.Word("unrestricted"), lang.Word("elastic"), lang.Word("clamped") };
    PropertyEnum(grid, lang.Word("movement_type"), pScrollView->m_MovementType, apMovementTypes,
                 IM_ARRAYSIZE(apMovementTypes));
    if (pScrollView->m_MovementType == 1)
    {
        PropertyFloat(grid, lang.Word("elasticity"), pScrollView->m_Elasticity, 0.01f, 0.0f, 10.0f, 1);
    }
    PropertyCheckbox(grid, lang.Word("inertia"), pScrollView->m_Inertia);
    if (pScrollView->m_Inertia)
    {
        PropertyFloat(grid, lang.Word("deceleration_rate"), pScrollView->m_DecelerationRate, 0.001f, 0.0f, 1.0f, 1);
    }
    PropertyFloat(grid, lang.Word("scroll_sensitivity"), pScrollView->m_ScrollSensitivity, 0.5f, 0.0f, 1000.0f);
    if (pScrollView->m_ContentEntityId < 0)
    {
        PropertyVec2(grid, lang.Word("content_size"), pScrollView->m_ContentSize, 1.0f);
    }
    PropertySpacer();
    PropertyCheckbox(grid, lang.Word("horizontal_scrollbar"), pScrollView->m_ShowHorizontalScrollbar);
    PropertyCheckbox(grid, lang.Word("vertical_scrollbar"), pScrollView->m_ShowVerticalScrollbar);
    PropertyColor(grid, lang.Word("background_color"), pScrollView->m_BackgroundColor);
    PropertyColor(grid, lang.Word("scrollbar_track_color"), pScrollView->m_ScrollbarTrackColor);
    PropertyColor(grid, lang.Word("scrollbar_thumb_color"), pScrollView->m_ScrollbarThumbColor);
    PropertyCheckbox(grid, lang.Word("raycast_target"), pScrollView->m_RaycastTarget);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

namespace
{
    template <typename TLayout>
    void DrawLinearLayoutProperties(CEditor& editor, CEntity& entity, TLayout& layout, const char* pTableId)
    {
        if (!BeginPropertyGrid(pTableId))
        {
            return;
        }
        SPropertyGrid grid{ &editor, &entity };
        DrawPaddingRows(grid, layout.m_Padding);
        PropertyFloat(grid, lang.Word("spacing"), layout.m_Spacing, 0.5f, 0.0f, 0.0f);
        PropertyEnum(grid, lang.Word("child_alignment"), layout.m_ChildAlignment,
                     TranslatedNames(A_CHILD_ALIGNMENT_KEYS).data(), IM_ARRAYSIZE(A_CHILD_ALIGNMENT_KEYS));
        PropertyCheckbox(grid, lang.Word("reverse_arrangement"), layout.m_ReverseArrangement);
        PropertyBoolPair(grid, lang.Word("control_child_size"), layout.m_ChildControlWidth,
                         layout.m_ChildControlHeight);
        PropertyBoolPair(grid, lang.Word("use_child_scale"), layout.m_ChildScaleWidth, layout.m_ChildScaleHeight);
        PropertyBoolPair(grid, lang.Word("child_force_expand"), layout.m_ChildForceExpandWidth,
                         layout.m_ChildForceExpandHeight);
        ImGui::EndTable();
        if (grid.m_Changed)
        {
            editor.m_SceneDirty = true;
        }
    }
} // anonymous

void CComponentUIHelper::DrawHorizontalLayoutComponent(CEditor& editor, CEntity& entity,
                                                       CHorizontalLayoutComponent* pLayout)
{
    if (pLayout)
    {
        DrawLinearLayoutProperties(editor, entity, *pLayout, "##HorizontalLayout");
    }
}

void CComponentUIHelper::DrawVerticalLayoutComponent(CEditor& editor, CEntity& entity,
                                                     CVerticalLayoutComponent* pLayout)
{
    if (pLayout)
    {
        DrawLinearLayoutProperties(editor, entity, *pLayout, "##VerticalLayout");
    }
}

void CComponentUIHelper::DrawGridLayoutComponent(CEditor& editor, CEntity& entity, CGridLayoutComponent* pLayout)
{
    if (!pLayout || !BeginPropertyGrid("##GridLayout"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    DrawPaddingRows(grid, pLayout->m_Padding);
    PropertyVec2(grid, lang.Word("cell_size"), pLayout->m_CellSize, 0.5f);
    PropertyVec2(grid, lang.Word("spacing"), pLayout->m_Spacing, 0.5f);
    const char* const apCorners[] = { lang.Word("upper_left"), lang.Word("upper_right"), lang.Word("lower_left"),
                                      lang.Word("lower_right") };
    PropertyEnum(grid, lang.Word("start_corner"), pLayout->m_StartCorner, apCorners, IM_ARRAYSIZE(apCorners));
    const char* const apAxes[] = { lang.Word("horizontal"), lang.Word("vertical") };
    PropertyEnum(grid, lang.Word("start_axis"), pLayout->m_StartAxis, apAxes, IM_ARRAYSIZE(apAxes));
    PropertyEnum(grid, lang.Word("child_alignment"), pLayout->m_ChildAlignment,
                 TranslatedNames(A_CHILD_ALIGNMENT_KEYS).data(), IM_ARRAYSIZE(A_CHILD_ALIGNMENT_KEYS));
    const char* const apConstraints[] = { lang.Word("flexible"), lang.Word("fixed_column_count"),
                                          lang.Word("fixed_row_count") };
    PropertyEnum(grid, lang.Word("constraint"), pLayout->m_Constraint, apConstraints, IM_ARRAYSIZE(apConstraints));
    if (pLayout->m_Constraint != EUiGridConstraint::FLEXIBLE)
    {
        PropertyInt(grid, lang.Word("constraint_count"), pLayout->m_ConstraintCount, 1, 10000, 1);
    }
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawCanvasGroupComponent(CEditor& editor, CEntity& entity, CCanvasGroupComponent* pGroup)
{
    if (!pGroup || !BeginPropertyGrid("##CanvasGroup"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertySlider(grid, lang.Word("alpha"), pGroup->m_Alpha, 0.0f, 1.0f);
    PropertyCheckbox(grid, lang.Word("interactable"), pGroup->m_Interactable);
    PropertyCheckbox(grid, lang.Word("blocks_raycasts"), pGroup->m_BlocksRaycasts);
    PropertyCheckbox(grid, lang.Word("ignore_parent_groups"), pGroup->m_IgnoreParentGroups);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawMaskComponent(CEditor& editor, CEntity& entity, CMaskComponent* pMask)
{
    if (!pMask || !BeginPropertyGrid("##Mask"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyCheckbox(grid, lang.Word("show_mask_graphic"), pMask->m_ShowMaskGraphic);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawRectMask2DComponent(CEditor& editor, CEntity& entity, CRectMask2DComponent* pRectMask)
{
    if (!pRectMask || !BeginPropertyGrid("##RectMask2D"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyLabel(lang.Word("slice_padding"), 0);
    ImGui::PushID("Padding");
    float aPadding[4] = { pRectMask->m_aPadding[0], pRectMask->m_aPadding[1], pRectMask->m_aPadding[2],
                          pRectMask->m_aPadding[3] };
    if (ImGui::DragFloat4("##padding", aPadding, 0.5f, 0.0f, 0.0f, "%g"))
    {
        std::copy(std::begin(aPadding), std::end(aPadding), pRectMask->m_aPadding.begin());
        grid.m_Changed = true;
    }
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("%s", lang.Word("left_bottom_right_top"));
    }
    TrackActivation(grid);
    ImGui::PopID();
    PropertyLabel(lang.Word("softness"), 0);
    ImGui::PushID("Softness");
    int aSoftness[2] = { pRectMask->m_aSoftness[0], pRectMask->m_aSoftness[1] };
    if (ImGui::DragInt2("##softness", aSoftness, 0.25f, 0, 10000))
    {
        pRectMask->m_aSoftness[0] = std::max(0, aSoftness[0]);
        pRectMask->m_aSoftness[1] = std::max(0, aSoftness[1]);
        grid.m_Changed = true;
    }
    TrackActivation(grid);
    ImGui::PopID();
    ImGui::EndTable();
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

void CComponentUIHelper::DrawAspectRatioFitterComponent(CEditor& editor, CEntity& entity,
                                                        CAspectRatioFitterComponent* pFitter)
{
    if (!pFitter || !BeginPropertyGrid("##AspectRatioFitter"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const char* const apModes[] = { lang.Word("none"), lang.Word("width_controls_height"),
                                    lang.Word("height_controls_width"), lang.Word("fit_in_parent"),
                                    lang.Word("envelope_parent") };
    PropertyEnum(grid, lang.Word("aspect_mode"), pFitter->m_AspectMode, apModes, IM_ARRAYSIZE(apModes));
    PropertyFloat(grid, lang.Word("aspect_ratio"), pFitter->m_AspectRatio, 0.01f, 0.001f, 1000.0f);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawContentSizeFitterComponent(CEditor& editor, CEntity& entity,
                                                        CContentSizeFitterComponent* pFitter)
{
    if (!pFitter || !BeginPropertyGrid("##ContentSizeFitter"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const char* const apFitModes[] = { lang.Word("unconstrained"), lang.Word("min_size"), lang.Word("preferred_size") };
    PropertyEnum(grid, lang.Word("horizontal_fit"), pFitter->m_HorizontalFit, apFitModes, IM_ARRAYSIZE(apFitModes));
    PropertyEnum(grid, lang.Word("vertical_fit"), pFitter->m_VerticalFit, apFitModes, IM_ARRAYSIZE(apFitModes));
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawLayoutElementComponent(CEditor& editor, CEntity& entity, CLayoutElementComponent* pElement)
{
    if (!pElement || !BeginPropertyGrid("##LayoutElement"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyCheckbox(grid, lang.Word("ignore_layout"), pElement->m_IgnoreLayout);
    if (!pElement->m_IgnoreLayout)
    {
        const auto optionalRow = [&](const char* pLabel, float& value, float defaultValue)
        {
            PropertyLabel(pLabel, 0);
            ImGui::PushID(pLabel);
            bool enabled = value >= 0.0f;
            if (ImGui::Checkbox("##enabled", &enabled))
            {
                editor.SaveState();
                value = enabled ? defaultValue : -1.0f;
                grid.m_Changed = true;
            }
            if (enabled)
            {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(-FLT_MIN);
                float edited = value;
                if (ImGui::DragFloat("##value", &edited, 0.5f, 0.0f, 100000.0f, "%g"))
                {
                    value = std::max(0.0f, edited);
                    grid.m_Changed = true;
                }
                TrackActivation(grid);
            }
            ImGui::PopID();
        };
        const Vec2 currentSize = [&]()
        {
            const CUiRectTransformComponent* pRect = entity.GetRectTransformComponent();
            return pRect ? pRect->m_Size : Vec2{ 0.0f, 0.0f };
        }();
        optionalRow(lang.Word("min_width"), pElement->m_MinWidth, currentSize.x);
        optionalRow(lang.Word("min_height"), pElement->m_MinHeight, currentSize.y);
        optionalRow(lang.Word("preferred_width"), pElement->m_PreferredWidth, currentSize.x);
        optionalRow(lang.Word("preferred_height"), pElement->m_PreferredHeight, currentSize.y);
        optionalRow(lang.Word("flexible_width"), pElement->m_FlexibleWidth, 1.0f);
        optionalRow(lang.Word("flexible_height"), pElement->m_FlexibleHeight, 1.0f);
    }
    PropertyInt(grid, lang.Word("layout_priority"), pElement->m_LayoutPriority, 0, 0);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawEffectComponent(CEditor& editor, CEntity& entity, Color& effectColor, Vec2& effectDistance,
                                             bool& useGraphicAlpha)
{
    if (!BeginPropertyGrid("##ShadowEffect"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    PropertyColor(grid, lang.Word("effect_color"), effectColor);
    PropertyVec2(grid, lang.Word("effect_distance"), effectDistance, 0.1f);
    PropertyCheckbox(grid, lang.Word("use_graphic_alpha"), useGraphicAlpha);
    ImGui::EndTable();
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawEventTriggerComponent(CEditor& editor, CEntity& entity, CEventTriggerComponent* pTrigger)
{
    if (!pTrigger)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    const char* const apEventNames[] = { "PointerEnter", "PointerExit", "PointerDown", "PointerUp",
                                         "PointerClick", "BeginDrag",   "Drag",        "EndDrag",
                                         "Drop",         "Select",      "Deselect",    "Submit" };
    int entryToRemove = -1;
    for (size_t entryIndex = 0; entryIndex < pTrigger->m_vEntries.size(); ++entryIndex)
    {
        SUiEventTriggerEntry& entry = pTrigger->m_vEntries[entryIndex];
        ImGui::PushID(static_cast<int>(entryIndex));
        const int eventIndex = std::clamp(static_cast<int>(entry.m_Event), 0, IM_ARRAYSIZE(apEventNames) - 1);
        const std::string title = std::string(apEventNames[eventIndex]) + " (BaseEventData)";
        DrawPersistentCalls(grid, title.c_str(), entry.m_vCalls);
        ImGui::SameLine();
        if (ImGui::SmallButton(lang.Word("remove")))
        {
            entryToRemove = static_cast<int>(entryIndex);
        }
        ImGui::PopID();
    }
    if (entryToRemove >= 0)
    {
        editor.SaveState();
        pTrigger->m_vEntries.erase(pTrigger->m_vEntries.begin() + entryToRemove);
        grid.m_Changed = true;
    }
    ImGui::Spacing();
    if (ImGui::Button(lang.Word("add_new_event_type"), ImVec2(-FLT_MIN, 0.0f)))
    {
        ImGui::OpenPopup("##AddEventType");
    }
    if (ImGui::BeginPopup("##AddEventType"))
    {
        for (int eventIndex = 0; eventIndex < IM_ARRAYSIZE(apEventNames); ++eventIndex)
        {
            const bool exists = std::any_of(pTrigger->m_vEntries.begin(), pTrigger->m_vEntries.end(),
                                            [eventIndex](const SUiEventTriggerEntry& entry)
                                            {
                                                return static_cast<int>(entry.m_Event) == eventIndex;
                                            });
            if (ImGui::MenuItem(apEventNames[eventIndex], nullptr, false, !exists))
            {
                editor.SaveState();
                SUiEventTriggerEntry entry;
                entry.m_Event = static_cast<EUiEventType>(eventIndex);
                pTrigger->m_vEntries.push_back(entry);
                grid.m_Changed = true;
            }
        }
        ImGui::EndPopup();
    }
    if (grid.m_Changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::PrepareAddedUiComponent(CEntity& entity, IComponent& component)
{
    switch (component.GetType())
    {
        case COMPONENT_BUTTON:
            AssignSelfTargetGraphic(entity, static_cast<CButtonComponent&>(component).m_Selectable);
            break;
        case COMPONENT_SLIDER:
            AssignSelfTargetGraphic(entity, static_cast<CSliderComponent&>(component).m_Selectable);
            break;
        case COMPONENT_TOGGLE:
            AssignSelfTargetGraphic(entity, static_cast<CToggleComponent&>(component).m_Selectable);
            break;
        default:
            break;
    }
}

void CComponentUIHelper::DrawUiComponent(CEditor& editor, CEntity& entity, CUiComponent* pUi)
{
    if (!pUi)
    {
        return;
    }

    bool changed = false;

    const char* apWidgetTypes[] = { lang.Word("button"), lang.Word("inputfield"), lang.Word("combo") };
    int currentType = static_cast<int>(pUi->m_WidgetType);
    if (ImGui::Combo(lang.Word("widget_type"), &currentType, apWidgetTypes, IM_ARRAYSIZE(apWidgetTypes)))
    {
        editor.SaveState();
        pUi->m_WidgetType = static_cast<EGuiWidgetType>(currentType);
        auto pComponents = entity.GetComponents();
        auto pText = pComponents->GetComponentOfType<CTextComponent>();
        auto pRectTransform = pComponents->GetComponentOfType<CUiRectTransformComponent>();
        if (pUi->m_WidgetType == EGuiWidgetType::BUTTON)
        {
            if (pText)
            {
                pText->m_Text = "Button";
                pText->m_HorizontalAlignment = EUiTextAlignment::CENTER;
            }
            if (pRectTransform)
            {
                pRectTransform->m_Size = { 150.0f, 30.0f };
            }
        }
        else if (pUi->m_WidgetType == EGuiWidgetType::INPUT_FIELD)
        {
            pUi->m_Placeholder = "InputField";
            if (pText)
            {
                pText->m_Text.clear();
                pText->m_HorizontalAlignment = EUiTextAlignment::LEFT;
            }
            if (pRectTransform)
            {
                pRectTransform->m_Size = { 260.0f, 30.0f };
            }
        }
        else if (pUi->m_WidgetType == EGuiWidgetType::COMBO)
        {
            pUi->m_vItems = { "Combo" };
            pUi->m_SelectedIndex = 0;
            if (pText)
            {
                pText->m_Text = "Combo";
                pText->m_HorizontalAlignment = EUiTextAlignment::LEFT;
            }
            if (pRectTransform)
            {
                pRectTransform->m_Size = { 260.0f, 30.0f };
            }
        }
        changed = true;
    }

    if (pUi->m_WidgetType == EGuiWidgetType::BUTTON)
    {
        ImGui::Spacing();
        ImGui::Separator();
        bool interactable = pUi->m_Interactable;
        if (ImGui::Checkbox(lang.Word("interactable"), &interactable))
        {
            editor.SaveState();
            pUi->m_Interactable = interactable;
            changed = true;
        }

        const char* apTransitionOptions[] = { lang.Word("none"), lang.Word("color_tint") };
        int transition = static_cast<int>(pUi->m_Transition);
        if (ImGui::Combo(lang.Word("transition"), &transition, apTransitionOptions, IM_ARRAYSIZE(apTransitionOptions)))
        {
            editor.SaveState();
            pUi->m_Transition = static_cast<EGuiButtonTransition>(transition);
            changed = true;
        }

        const char* apTargetGraphics[] = { lang.Word("button_background") };
        int targetGraphic = 0;
        ImGui::BeginDisabled();
        ImGui::Combo(lang.Word("target_graphic"), &targetGraphic, apTargetGraphics, IM_ARRAYSIZE(apTargetGraphics));
        ImGui::EndDisabled();

        ImGui::BeginDisabled(pUi->m_Transition == EGuiButtonTransition::NONE);
        changed |= EditGuiColor4(editor, lang.Word("normal_color"), pUi->m_NormalColor);
        changed |= EditGuiColor4(editor, lang.Word("highlighted_color"), pUi->m_HighlightedColor);
        changed |= EditGuiColor4(editor, lang.Word("pressed_color"), pUi->m_PressedColor);
        changed |= EditGuiColor4(editor, lang.Word("selected_color"), pUi->m_SelectedColor);
        changed |= EditGuiColor4(editor, lang.Word("disabled_color"), pUi->m_DisabledColor);

        float colorMultiplier = pUi->m_ColorMultiplier;
        const bool colorMultChanged =
            ImGui::SliderFloat(lang.Word("color_multiplier"), &colorMultiplier, 0.0f, 2.0f, "%.2f");
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
        if (colorMultChanged)
        {
            pUi->m_ColorMultiplier = colorMultiplier;
            changed = true;
        }

        float fadeDuration = pUi->m_FadeDuration;
        const bool fadeDurationChanged =
            ImGui::SliderFloat(lang.Word("fade_duration"), &fadeDuration, 0.0f, 1.0f, "%.2f s");
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
        if (fadeDurationChanged)
        {
            pUi->m_FadeDuration = fadeDuration;
            changed = true;
        }
        ImGui::EndDisabled();

        ImGui::Spacing();
        ImGui::Separator();
        const char* apNavigationOptions[] = { lang.Word("automatic"), lang.Word("none") };
        int navigation = static_cast<int>(pUi->m_Navigation);
        if (ImGui::Combo(lang.Word("navigation"), &navigation, apNavigationOptions, IM_ARRAYSIZE(apNavigationOptions)))
        {
            editor.SaveState();
            pUi->m_Navigation = static_cast<EGuiButtonNavigation>(navigation);
            changed = true;
        }
        if (ImGui::Button(lang.Word("visualize"), ImVec2(-1.0f, 0.0f)))
        {
            editor.SaveState();
            pUi->m_ShowNavigationVisualization = !pUi->m_ShowNavigationVisualization;
            changed = true;
        }
    }

    if (pUi->m_WidgetType == EGuiWidgetType::INPUT_FIELD)
    {
        char aPhBuf[256] = {};
        std::snprintf(aPhBuf, sizeof(aPhBuf), "%s", pUi->m_Placeholder.c_str());
        const bool phChanged = ImGui::InputText(lang.Word("placeholder"), aPhBuf, sizeof(aPhBuf));
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
        if (phChanged)
        {
            pUi->m_Placeholder = aPhBuf;
            changed = true;
        }
    }
    else if (pUi->m_WidgetType == EGuiWidgetType::COMBO)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("%s", lang.Word("combo_items"));
        int removeIdx = -1;
        for (int i = 0; i < static_cast<int>(pUi->m_vItems.size()); ++i)
        {
            ImGui::PushID(i);
            char aItemBuf[256] = {};
            std::snprintf(aItemBuf, sizeof(aItemBuf), "%s", pUi->m_vItems[static_cast<size_t>(i)].c_str());
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 36.0f);
            const bool itemChanged = ImGui::InputText("##item", aItemBuf, sizeof(aItemBuf));
            if (ImGui::IsItemActivated())
            {
                editor.SaveState();
            }
            if (itemChanged)
            {
                pUi->m_vItems[static_cast<size_t>(i)] = aItemBuf;
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("X", ImVec2(28.0f, 0.0f)))
            {
                removeIdx = i;
            }
            ImGui::PopID();
        }
        if (removeIdx >= 0 && removeIdx < static_cast<int>(pUi->m_vItems.size()))
        {
            editor.SaveState();
            pUi->m_vItems.erase(pUi->m_vItems.begin() + removeIdx);
            if (pUi->m_SelectedIndex >= static_cast<int>(pUi->m_vItems.size()))
            {
                pUi->m_SelectedIndex = std::max(0, static_cast<int>(pUi->m_vItems.size()) - 1);
            }
            changed = true;
        }
        if (ImGui::Button(lang.Word("add_item"), ImVec2(-1.0f, 0.0f)))
        {
            editor.SaveState();
            pUi->m_vItems.push_back("New Item " + std::to_string(pUi->m_vItems.size() + 1));
            changed = true;
        }
        if (!pUi->m_vItems.empty())
        {
            int sel = std::clamp(pUi->m_SelectedIndex, 0, static_cast<int>(pUi->m_vItems.size()) - 1);
            const bool selChanged =
                ImGui::SliderInt(lang.Word("selected_index"), &sel, 0, static_cast<int>(pUi->m_vItems.size()) - 1);
            if (ImGui::IsItemActivated())
            {
                editor.SaveState();
            }
            if (selChanged)
            {
                pUi->m_SelectedIndex = sel;
                pUi->m_RuntimeDesc.m_SelectedIndex = sel;
                changed = true;
            }
        }
    }

    if (pUi->m_WidgetType == EGuiWidgetType::BUTTON)
    {
        ImGui::Spacing();
        ImGui::TextDisabled(lang.Word("clicks_in_play_mode_n"), pUi->m_RuntimeDesc.m_ClickCount);
    }

    if (changed)
    {
        pUi->m_Name = pUi->GetTypeName();
        auto pComponents = entity.GetComponents();
        pUi->SyncToRuntimeDesc(pComponents->GetComponentOfType<CUiRectTransformComponent>().get(),
                               pComponents->GetComponentOfType<CTextComponent>().get());
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawRigidbodyComponent(CEditor& editor, CEntity& entity, CRigidbodyComponent* pBody)
{
    if (!pBody)
    {
        return;
    }

    bool changed = false;

    const auto beginPropertyTable = [](const char* pTableId) -> bool
    {
        if (!ImGui::BeginTable(pTableId, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoBordersInBody))
        {
            return false;
        }
        ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch, 0.42f);
        ImGui::TableSetupColumn("Control", ImGuiTableColumnFlags_WidthStretch, 0.58f);
        return true;
    };

    const auto drawRowLabel = [](const char* pLabel, float indent = 0.0f)
    {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (indent > 0.0f)
        {
            ImGui::Indent(indent);
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(pLabel);
        if (indent > 0.0f)
        {
            ImGui::Unindent(indent);
        }
        ImGui::TableNextColumn();
    };

    const auto drawReadOnlyVec3 = [](const char* pIdPrefix, const Vec3& v)
    {
        const float avail = ImGui::GetContentRegionAvail().x;
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float labelW = ImGui::CalcTextSize("X").x + spacing;
        const float fieldW = std::max(28.0f, (avail - labelW * 3.0f - spacing * 2.0f) / 3.0f);

        float x = v.x;
        float y = v.y;
        float z = v.z;

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("X");
        ImGui::SameLine(0.0f, spacing);
        ImGui::SetNextItemWidth(fieldW);
        ImGui::InputFloat((std::string("##") + pIdPrefix + "_X").c_str(), &x, 0.0f, 0.0f, "%g",
                          ImGuiInputTextFlags_ReadOnly);

        ImGui::SameLine(0.0f, spacing);
        ImGui::TextUnformatted("Y");
        ImGui::SameLine(0.0f, spacing);
        ImGui::SetNextItemWidth(fieldW);
        ImGui::InputFloat((std::string("##") + pIdPrefix + "_Y").c_str(), &y, 0.0f, 0.0f, "%g",
                          ImGuiInputTextFlags_ReadOnly);

        ImGui::SameLine(0.0f, spacing);
        ImGui::TextUnformatted("Z");
        ImGui::SameLine(0.0f, spacing);
        ImGui::SetNextItemWidth(fieldW);
        ImGui::InputFloat((std::string("##") + pIdPrefix + "_Z").c_str(), &z, 0.0f, 0.0f, "%g",
                          ImGuiInputTextFlags_ReadOnly);
    };

    if (beginPropertyTable("##RigidbodyMainTable"))
    {
        drawRowLabel(lang.Word("mass"));
        ImGui::SetNextItemWidth(-FLT_MIN);
        float mass = pBody->m_Mass;
        if (ImGui::DragFloat("##RbMass", &mass, 0.1f, 0.001f, 100000.0f, "%g"))
        {
            pBody->m_Mass = std::max(0.001f, mass);
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        drawRowLabel(lang.Word("drag"));
        ImGui::SetNextItemWidth(-FLT_MIN);
        float drag = pBody->m_LinearDrag;
        if (ImGui::DragFloat("##RbDrag", &drag, 0.01f, 0.0f, 10000.0f, "%g"))
        {
            pBody->m_LinearDrag = std::max(0.0f, drag);
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        drawRowLabel(lang.Word("angular_drag"));
        ImGui::SetNextItemWidth(-FLT_MIN);
        float angularDrag = pBody->m_AngularDrag;
        if (ImGui::DragFloat("##RbAngularDrag", &angularDrag, 0.05f, 0.0f, 10000.0f, "%g"))
        {
            pBody->m_AngularDrag = std::max(0.0f, angularDrag);
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        drawRowLabel(lang.Word("use_gravity"));
        if (ImGui::Checkbox("##RbUseGravity", &pBody->m_UseGravity))
        {
            editor.SaveState();
            changed = true;
        }

        if (pBody->m_UseGravity)
        {
            drawRowLabel(lang.Word("gravity_scale"));
            ImGui::SetNextItemWidth(-FLT_MIN);
            float gravScale = pBody->m_GravityScale;
            if (ImGui::DragFloat("##RbGravityScale", &gravScale, 0.05f, -100.0f, 100.0f, "%g"))
            {
                pBody->m_GravityScale = gravScale;
                changed = true;
            }
            if (ImGui::IsItemActivated())
            {
                editor.SaveState();
            }
        }

        drawRowLabel(lang.Word("is_kinematic"));
        if (ImGui::Checkbox("##RbIsKinematic", &pBody->m_IsKinematic))
        {
            editor.SaveState();
            changed = true;
        }

        drawRowLabel(lang.Word("interpolate"));
        ImGui::SetNextItemWidth(-FLT_MIN);
        const char* apInterpolateModes[] = { lang.Word("none"), lang.Word("interpolate"), lang.Word("extrapolate") };
        int interpolateMode = static_cast<int>(pBody->m_Interpolate);
        if (ImGui::Combo("##RbInterpolate", &interpolateMode, apInterpolateModes, IM_ARRAYSIZE(apInterpolateModes)))
        {
            editor.SaveState();
            pBody->m_Interpolate = static_cast<ERigidbodyInterpolate>(interpolateMode);
            changed = true;
        }

        drawRowLabel(lang.Word("collision_detection"));
        ImGui::SetNextItemWidth(-FLT_MIN);
        const char* apCollisionModes[] = { lang.Word("discrete"), lang.Word("continuous"),
                                           lang.Word("continuous_dynamic"), lang.Word("continuous_speculative") };
        int collisionMode = static_cast<int>(pBody->m_CollisionDetection);
        if (ImGui::Combo("##RbCollisionDetection", &collisionMode, apCollisionModes, IM_ARRAYSIZE(apCollisionModes)))
        {
            editor.SaveState();
            pBody->m_CollisionDetection = static_cast<ECollisionDetectionMode>(collisionMode);
            changed = true;
        }

        ImGui::EndTable();
    }

    if (ImGui::TreeNodeEx("Constraints##RbConstraints",
                          ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen))
    {
        if (beginPropertyTable("##RigidbodyConstraintsTable"))
        {
            drawRowLabel(lang.Word("freeze_position"), 12.0f);
            if (ImGui::Checkbox("X##RbFreezePosX", &pBody->m_FreezePositionX))
            {
                editor.SaveState();
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::Checkbox("Y##RbFreezePosY", &pBody->m_FreezePositionY))
            {
                editor.SaveState();
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::Checkbox("Z##RbFreezePosZ", &pBody->m_FreezePositionZ))
            {
                editor.SaveState();
                changed = true;
            }

            drawRowLabel(lang.Word("freeze_rotation"), 12.0f);
            if (ImGui::Checkbox("X##RbFreezeRotX", &pBody->m_FreezeRotationX))
            {
                editor.SaveState();
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::Checkbox("Y##RbFreezeRotY", &pBody->m_FreezeRotationY))
            {
                editor.SaveState();
                changed = true;
            }
            ImGui::SameLine();
            if (ImGui::Checkbox("Z##RbFreezeRotZ", &pBody->m_FreezeRotationZ))
            {
                editor.SaveState();
                changed = true;
            }

            ImGui::EndTable();
        }
        ImGui::TreePop();
    }

    if (ImGui::TreeNodeEx("Info##RbInfo", ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_DefaultOpen))
    {
        const CCollisionComponent* pCollider = entity.GetCollisionComponent();
        const CTransformComponent* pTransform = entity.GetTransformComponent();

        const Vec3 localCom = pCollider ? pCollider->m_Center : Vec3{ 0.0f, 0.0f, 0.0f };
        Vec3 worldCom = pTransform ? (pTransform->m_Position + localCom) : localCom;
        const int entityIndex = editor.m_Scene.FindEntityIndexById(entity.m_Id);
        if (entityIndex >= 0)
        {
            const Mat4 world = quark::ComposeWorld(editor.m_Scene, entityIndex);
            worldCom = Vec3(world * localCom);
        }

        const float mass = std::max(pBody->m_Mass, 0.001f);
        const quark::physics::SInertiaTensorInfo inertiaInfo =
            quark::physics::CPhysicsWorld::ComputeInertiaTensor(entity, mass);
        Vec3 inertia = inertiaInfo.m_Diagonal;
        const Vec3 inertiaRotation = inertiaInfo.m_RotationDeg;
        if (pBody->m_FreezeRotationX)
        {
            inertia.x = 0.0f;
        }
        if (pBody->m_FreezeRotationY)
        {
            inertia.y = 0.0f;
        }
        if (pBody->m_FreezeRotationZ)
        {
            inertia.z = 0.0f;
        }

        ImGui::BeginDisabled(true);
        if (beginPropertyTable("##RigidbodyInfoTable"))
        {
            drawRowLabel(lang.Word("speed"), 12.0f);
            ImGui::SetNextItemWidth(-FLT_MIN);
            float speed = pBody->m_Velocity.length();
            ImGui::InputFloat("##RbInfoSpeed", &speed, 0.0f, 0.0f, "%g", ImGuiInputTextFlags_ReadOnly);

            drawRowLabel(lang.Word("velocity"), 12.0f);
            drawReadOnlyVec3("RbInfoVel", pBody->m_Velocity);

            drawRowLabel(lang.Word("angular_velocity"), 12.0f);
            drawReadOnlyVec3("RbInfoAngVel", pBody->m_AngularVelocity);

            drawRowLabel(lang.Word("inertia_tensor"), 12.0f);
            drawReadOnlyVec3("RbInfoInertia", inertia);

            drawRowLabel(lang.Word("inertia_tensor_rotation"), 12.0f);
            drawReadOnlyVec3("RbInfoInertiaRot", inertiaRotation);

            drawRowLabel(lang.Word("local_center_of_mass"), 12.0f);
            drawReadOnlyVec3("RbInfoLocalCom", localCom);

            drawRowLabel(lang.Word("world_center_of_mass"), 12.0f);
            drawReadOnlyVec3("RbInfoWorldCom", worldCom);

            drawRowLabel(lang.Word("sleep_state"), 12.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(pBody->m_IsSleeping ? lang.Word("rb_sleeping") : lang.Word("awake"));

            ImGui::EndTable();
        }
        ImGui::EndDisabled();
        ImGui::TreePop();
    }

    if (changed)
    {
        editor.m_SceneDirty = true;
    }
}

namespace
{
    struct SAddComponentEntry
    {
        std::string m_Category;
        std::string m_Label;
        std::string m_TypeName;
        std::string m_ScriptClass;
        bool m_RequiresRect = false;
        bool m_Available = true;
    };

    std::string ToLowerAscii(const std::string& text)
    {
        std::string lower = text;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char character)
                       {
                           return static_cast<char>(std::tolower(character));
                       });
        return lower;
    }

    std::vector<SAddComponentEntry> BuildAddComponentEntries(CEditor& editor, CComponentManager& components)
    {
        struct SBuiltInEntry
        {
            const char* m_pCategory;
            const char* m_pLabel;
            const char* m_pTypeName;
            bool m_RequiresRect;
        };
        const SBuiltInEntry aBuiltIns[] = {
            { "", "Mesh", "Mesh", false },
            { "", lang.Word("material"), "Material", false },
            { "physics", lang.Word("collision"), "Collision", false },
            { "physics", "Rigidbody", "Rigidbody", false },
            { "physics_2d", "Rigidbody 2D", "Rigidbody 2D", false },
            { "physics_2d", "Box Collider 2D", "Box Collider 2D", false },
            { "physics_2d", "Circle Collider 2D", "Circle Collider 2D", false },
            { "physics_2d", "Tilemap Collider 2D", "Tilemap Collider 2D", false },
            { "rendering", "Sprite Renderer", "Sprite Renderer", false },
            { "rendering", "Tilemap", "Tilemap", false },
            { "animation", "Animator", "Animator", false },
            { "rendering", "Camera", "Camera", false },
            { "rendering", lang.Word("light"), "Light", false },
            { "rendering", lang.Word("text"), "3D Text", false },
            { "rendering", "Pixel Perfect Camera", "Pixel Perfect Camera", false },
            { "audio", "Audio Source", "Audio Source", false },
            { "audio", "Audio Listener", "Audio Listener", false },
            { "effects", "Particle System", "Particle System", false },
            { "ui", "Canvas", "Canvas", false },
            { "ui", "Canvas Scaler", "Canvas Scaler", false },
            { "ui", "Rect Transform", "Rect Transform", true },
            { "ui", "Image", "Image", true },
            { "ui", "Panel", "Panel", true },
            { "ui", "Text", "Text", true },
            { "ui", "Button", "Button", true },
            { "ui", "Toggle", "Toggle", true },
            { "ui", "Toggle Group", "Toggle Group", false },
            { "ui", "Slider", "Slider", true },
            { "ui", "Scroll View", "Scroll View", true },
            { "ui", "Progress Bar", "Progress Bar", true },
            { "ui", "Mask", "Mask", true },
            { "ui", "Rect Mask 2D", "Rect Mask 2D", true },
            { "ui", "Canvas Group", "Canvas Group", false },
            { "ui", "Legacy UI", "UI", false },
            { "ui_effects", "Shadow", "Shadow", true },
            { "ui_effects", "Outline", "Outline", true },
            { "layout", "Horizontal Layout Group", "Horizontal Layout Group", true },
            { "layout", "Vertical Layout Group", "Vertical Layout Group", true },
            { "layout", "Grid Layout Group", "Grid Layout Group", true },
            { "layout", "Layout Element", "Layout Element", true },
            { "layout", "Content Size Fitter", "Content Size Fitter", true },
            { "layout", "Aspect Ratio Fitter", "Aspect Ratio Fitter", true },
            { "event", "Graphic Raycaster", "Graphic Raycaster", false },
            { "event", "Event Trigger", "Event Trigger", false },
        };
        std::vector<SAddComponentEntry> vEntries;
        for (const SBuiltInEntry& builtIn : aBuiltIns)
        {
            SAddComponentEntry entry;
            entry.m_Category = *builtIn.m_pCategory ? lang.Word(builtIn.m_pCategory) : "";
            entry.m_Label = builtIn.m_pLabel;
            entry.m_TypeName = builtIn.m_pTypeName;
            entry.m_RequiresRect = builtIn.m_RequiresRect;
            const std::shared_ptr<IComponent> pProbe = editor.m_ComponentFactories.Create(builtIn.m_pTypeName);
            entry.m_Available = pProbe && !components.HasComponentOfType(pProbe->GetType());
            vEntries.push_back(entry);
        }
        const CScriptComponent* pScript = components.GetScript();
        const bool canAddScript = !pScript || pScript->m_ScriptName.empty();
        for (const quark::script::SParsedScriptInfo& info : quark::script::CScriptEngine::Get().GetAvailableScripts())
        {
            SAddComponentEntry entry;
            entry.m_Category = lang.Word("scripts");
            entry.m_Label = info.m_ClassName;
            entry.m_TypeName = "Script";
            entry.m_ScriptClass = info.m_ClassName;
            entry.m_Available = canAddScript;
            vEntries.push_back(entry);
        }
        return vEntries;
    }

    bool FitColliderToSprite(const CEntity& entity, CCollider2DComponent& collider)
    {
        const CSpriteRendererComponent* pRenderer = entity.Get<CSpriteRendererComponent>();
        const quark::SSprite sprite = pRenderer ? quark::CSpriteSystem::Get().GetSprite(*pRenderer) : quark::SSprite{};
        if (!sprite.m_IsValid)
        {
            return false;
        }
        const Rectangle bounds = quark::sprites::LocalBounds(sprite, pRenderer->m_FlipX, pRenderer->m_FlipY);
        collider.m_Offset = { bounds.x + bounds.width * 0.5f, bounds.y + bounds.height * 0.5f };
        if (collider.GetType() == COMPONENT_BOX_COLLIDER_2D)
        {
            static_cast<CBoxCollider2DComponent&>(collider).m_Size = { bounds.width, bounds.height };
        }
        else
        {
            static_cast<CCircleCollider2DComponent&>(collider).m_Radius = std::max(bounds.width, bounds.height) * 0.5f;
        }
        return true;
    }

    void AddComponentFromEntry(CEditor& editor, CEntity& entity, const SAddComponentEntry& entry)
    {
        CComponentManager* pComponents = entity.GetComponents();
        if (!pComponents || !entry.m_Available)
        {
            return;
        }
        editor.SaveState();
        if (!entry.m_ScriptClass.empty())
        {
            const auto& vScripts = quark::script::CScriptEngine::Get().GetAvailableScripts();
            const auto it = std::find_if(vScripts.begin(), vScripts.end(),
                                         [&entry](const quark::script::SParsedScriptInfo& info)
                                         {
                                             return info.m_ClassName == entry.m_ScriptClass;
                                         });
            CScriptComponent* pScript = pComponents->GetScript();
            if (!pScript)
            {
                pComponents->AddComponent(std::make_shared<CScriptComponent>());
                pScript = pComponents->GetScript();
            }
            if (pScript && it != vScripts.end())
            {
                pScript->m_ScriptName = it->m_ClassName;
                pScript->m_ScriptPath = it->m_HeaderPath;
                pScript->SyncWithHeaderFields(it->m_vFields);
            }
        }
        else if (entry.m_TypeName == "Mesh")
        {
            auto pMesh = std::make_shared<CMeshComponent>();
            pComponents->AddComponent(pMesh);
            if (!pComponents->HasComponentOfType(COMPONENT_MATERIAL))
            {
                pComponents->AddComponent(std::make_shared<CMaterialComponent>());
            }
            for (CModelAsset& asset : editor.m_Assets.Models())
            {
                if (asset.m_IsProcedural && asset.m_Type == OBJECT_CUBE)
                {
                    CMeshComponent* pAdded = entity.GetMeshComponent();
                    pAdded->m_Type = OBJECT_CUBE;
                    pAdded->m_pAsset = &asset;
                    pAdded->m_AssetName = asset.m_Name;
                    CModelService::UpdateModel(&entity, editor.m_Text);
                    CEntityTextureService::MarkEntityBoundsDirty(&entity);
                    CEntityTextureService::MarkEntityUVDirty(&entity);
                    CEntityTextureService::StoreUV(&entity);
                    CEntityTextureService::StoreMaterialTextures(&entity);
                    break;
                }
            }
        }
        else if (entry.m_TypeName == "Light")
        {
            auto pLight = std::make_shared<CLightComponent>();
            if (const CTransformComponent* pTransform = entity.GetTransformComponent())
            {
                pLight->m_Light.m_Position = pTransform->m_Position;
            }
            pComponents->AddComponent(pLight);
        }
        else if (entry.m_TypeName == "UI")
        {
            pComponents->RemoveMeshAndMaterialForUi();
            auto pText = std::make_shared<CTextComponent>();
            pText->m_Text = "Button";
            pComponents->AddComponent(std::make_shared<CUiRectTransformComponent>());
            pComponents->AddComponent(std::make_shared<CUiComponent>());
            pComponents->AddComponent(pText);
            pComponents->RemoveMeshAndMaterialForUi();
        }
        else
        {
            std::shared_ptr<IComponent> pCreated = editor.m_ComponentFactories.Create(entry.m_TypeName);
            if (!pCreated)
            {
                return;
            }
            const bool isCanvas = pCreated->GetType() == COMPONENT_CANVAS;
            if (entry.m_RequiresRect || isCanvas)
            {
                pComponents->RemoveMeshAndMaterialForUi(isCanvas);
            }
            if (entry.m_RequiresRect && !pComponents->GetComponentOfType<CUiRectTransformComponent>())
            {
                pComponents->AddComponent(std::make_shared<CUiRectTransformComponent>());
            }
            CComponentUIHelper::PrepareAddedUiComponent(entity, *pCreated);
            if (auto* pCollider = dynamic_cast<CCollider2DComponent*>(pCreated.get()))
            {
                FitColliderToSprite(entity, *pCollider);
            }
            pComponents->AddComponent(pCreated);
        }
        editor.m_SceneDirty = true;
    }

    bool DrawAddComponentItem(const SAddComponentEntry& entry, bool selected)
    {
        ImGui::BeginDisabled(!entry.m_Available);
        const bool clicked = ImGui::Selectable(entry.m_Label.c_str(), selected);
        ImGui::EndDisabled();
        return clicked && entry.m_Available;
    }
} // anonymous

namespace
{
    const char* const A_SIMULATION_SPACE_KEYS[] = { "local", "world" };

    bool BeginParticleModule(SPropertyGrid& grid, const char* pLabel, bool* pEnabled, bool openByDefault = false)
    {
        ImGui::PushID(pLabel);
        const ImGuiStyle& style = ImGui::GetStyle();
        const float headerStartX = ImGui::GetCursorPosX();
        const std::string headerLabel = std::string(pEnabled ? "      " : "") + pLabel + "###ModuleHeader";
        const ImGuiTreeNodeFlags defaultOpen = openByDefault ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None;
        const bool open = ImGui::CollapsingHeader(headerLabel.c_str(), defaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
        if (pEnabled)
        {
            const float headerY = ImGui::GetItemRectMin().y;
            const float headerHeight = ImGui::GetItemRectSize().y;
            const ImVec2 cursorAfterHeader = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos(ImVec2(ImGui::GetWindowPos().x + headerStartX +
                                                 ImGui::GetTreeNodeToLabelSpacing() - ImGui::GetScrollX(),
                                             headerY + (headerHeight - ImGui::GetFontSize()) * 0.5f));
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(style.FramePadding.x, 0.0f));
            bool enabled = *pEnabled;
            if (ImGui::Checkbox("##ModuleEnabled", &enabled))
            {
                grid.m_pEditor->SaveState();
                *pEnabled = enabled;
                grid.m_Changed = true;
            }
            ImGui::PopStyleVar();
            ImGui::SetCursorScreenPos(cursorAfterHeader);
        }
        if (open)
        {
            ImGui::BeginDisabled(pEnabled && !*pEnabled);
            if (BeginPropertyGrid("##Module"))
            {
                return true;
            }
            ImGui::EndDisabled();
        }
        ImGui::PopID();
        return false;
    }

    void EndParticleModule()
    {
        ImGui::EndTable();
        ImGui::EndDisabled();
        ImGui::PopID();
    }

    bool DrawRandomModeButton(SPropertyGrid& grid, const char* pConstantLabel, const char* pRandomLabel, bool& random)
    {
        bool changed = false;
        if (ImGui::ArrowButton("##mode", ImGuiDir_Down))
        {
            ImGui::OpenPopup("##mode_popup");
        }
        if (ImGui::BeginPopup("##mode_popup"))
        {
            for (const bool option : { false, true })
            {
                if (ImGui::MenuItem(option ? pRandomLabel : pConstantLabel, nullptr, random == option) &&
                    random != option)
                {
                    grid.m_pEditor->SaveState();
                    random = option;
                    grid.m_Changed = true;
                    changed = true;
                }
            }
            ImGui::EndPopup();
        }
        return changed;
    }

    void PropertyParticleRange(SPropertyGrid& grid, const char* pLabel, quark::SParticleRange& range, float speed,
                               float minValue, float maxValue)
    {
        PropertyLabel(pLabel, 0);
        ImGui::PushID(pLabel);
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float available = ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - spacing;
        const int fieldCount = range.m_Random ? 2 : 1;
        const float fieldWidth = std::max(
            24.0f, (available - spacing * static_cast<float>(fieldCount - 1)) / static_cast<float>(fieldCount));
        float* apValues[] = { &range.m_Min, &range.m_Max };
        for (int field = 0; field < fieldCount; ++field)
        {
            ImGui::PushID(field);
            ImGui::SetNextItemWidth(fieldWidth);
            float edited = *apValues[field];
            if (ImGui::DragFloat("##value", &edited, speed, minValue, maxValue, "%g"))
            {
                *apValues[field] = std::clamp(edited, minValue, maxValue);
                grid.m_Changed = true;
            }
            if (ImGui::IsItemActivated())
            {
                grid.m_pEditor->SaveState();
            }
            ImGui::PopID();
            ImGui::SameLine(0.0f, spacing);
        }
        const float constant = range.m_Min;
        if (DrawRandomModeButton(grid, lang.Word("constant"), lang.Word("random_between_two_constants"),
                                 range.m_Random) &&
            range.m_Random)
        {
            range.m_Max = constant;
        }
        ImGui::PopID();
    }

    void PropertyParticleColor(SPropertyGrid& grid, const char* pLabel, quark::SParticleColorRange& range)
    {
        PropertyColor(grid, pLabel, range.m_Min);
        if (range.m_Random)
        {
            PropertyColor(grid, "##second_color", range.m_Max);
        }
        PropertyLabel("", 0);
        ImGui::PushID("ColorMode");
        int mode = range.m_Random ? 1 : 0;
        const char* const apModes[] = { lang.Word("color"), lang.Word("random_between_two_colors") };
        if (ImGui::Combo("##mode", &mode, apModes, IM_ARRAYSIZE(apModes)) && (mode == 1) != range.m_Random)
        {
            grid.m_pEditor->SaveState();
            range.m_Random = mode == 1;
            grid.m_Changed = true;
        }
        ImGui::PopID();
    }

    void PropertyTexture(SPropertyGrid& grid, const char* pLabel, std::string& texturePath, const char* pEmptyLabel,
                         std::span<const char* const> builtIns = {})
    {
        PropertyLabel(pLabel, 0);
        ImGui::PushID(pLabel);
        CEditor& editor = *grid.m_pEditor;
        const ImGuiStyle& style = ImGui::GetStyle();
        const float spacing = style.ItemInnerSpacing.x;
        const float browseWidth = ImGui::CalcTextSize("...").x + style.FramePadding.x * 2.0f;
        const std::string preview =
            texturePath.empty() ? std::string(pEmptyLabel) : std::filesystem::path(texturePath).stem().string();
        const auto assign = [&](const std::string& newPath)
        {
            if (newPath != texturePath)
            {
                editor.SaveState();
                texturePath = newPath;
                grid.m_Changed = true;
            }
        };
        ImGui::SetNextItemWidth(std::max(40.0f, ImGui::GetContentRegionAvail().x - browseWidth - spacing));
        if (ImGui::BeginCombo("##texture", preview.c_str(), ImGuiComboFlags_HeightLarge))
        {
            if (ImGui::IsWindowAppearing())
            {
                RefreshSpritePaths(editor);
            }
            if (ImGui::Selectable(pEmptyLabel, texturePath.empty()))
            {
                assign("");
            }
            for (const char* pBuiltIn : builtIns)
            {
                if (ImGui::Selectable(pBuiltIn, texturePath == pBuiltIn))
                {
                    assign(pBuiltIn);
                }
            }
            for (const std::string& path : editor.m_Ui.m_Inspector.m_vSpritePaths)
            {
                const std::string relative = ToResourceRelativePath(editor, path);
                const std::string itemLabel = std::filesystem::path(path).filename().string() + "##" + path;
                if (ImGui::Selectable(itemLabel.c_str(), texturePath == relative))
                {
                    assign(relative);
                }
                ImGui::SetItemTooltip("%s", relative.c_str());
            }
            ImGui::EndCombo();
        }
        const std::filesystem::path& draggedAsset = editor.m_Ui.m_AssetBrowser.m_Drag.m_FilePath;
        if (editor.m_Ui.m_Layout.m_FileDragging && IsSpriteExtension(ToLowerAscii(draggedAsset.extension().string())) &&
            ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
        {
            ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                ImGui::GetColorU32(ImGuiCol_DragDropTarget), style.FrameRounding, 2.0f);
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
                assign(ToResourceRelativePath(editor, draggedAsset));
            }
        }
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button("..."))
        {
            const std::string browsed = BrowseForFileDialog(
                "Image Files (*.png;*.jpg;*.jpeg;*.bmp;*.tga)",
                "Image Files (*.png;*.jpg;*.jpeg;*.bmp;*.tga)\0*.png;*.jpg;*.jpeg;*.bmp;*.tga\0All Files (*.*)\0*.*\0");
            if (!browsed.empty())
            {
                assign(ToResourceRelativePath(editor, browsed));
            }
        }
        ImGui::PopID();
    }

    void PropertySortingLayer(SPropertyGrid& grid, int& layerId, int& orderInLayer)
    {
        const quark::CSortingLayers& sortingLayers = quark::CSortingLayers::Get();
        PropertyLabel(lang.Word("sorting_layer"), 0);
        const std::string* pName = sortingLayers.FindName(layerId);
        const std::string preview = pName ? *pName : "(missing)";
        if (ImGui::BeginCombo("##SortingLayer", preview.c_str()))
        {
            for (const quark::SSortingLayer& layer : sortingLayers.GetSettings().m_vLayers)
            {
                ImGui::PushID(layer.m_Id);
                if (ImGui::Selectable(layer.m_Name.c_str(), layer.m_Id == layerId) && layer.m_Id != layerId)
                {
                    grid.m_pEditor->SaveState();
                    layerId = layer.m_Id;
                    grid.m_Changed = true;
                }
                ImGui::PopID();
            }
            ImGui::Separator();
            if (ImGui::Selectable(lang.Word("add_sorting_layer_2")))
            {
                grid.m_pEditor->OpenSortingLayerSettings();
            }
            ImGui::EndCombo();
        }
        PropertyInt(grid, lang.Word("order_in_layer"), orderInLayer, MIN_ORDER_IN_LAYER, MAX_ORDER_IN_LAYER);
    }

    bool DrawSpriteSheetPicker(const std::string& path, int& selectedIndex, int spriteCount)
    {
        constexpr float THUMBNAIL_SIZE = 36.0f;
        bool changed = false;
        constexpr float PICKER_HEIGHT = 140.0f;
        ImGui::BeginChild("##SpriteSheet", ImVec2(0.0f, PICKER_HEIGHT), ImGuiChildFlags_Borders);
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float buttonWidth = THUMBNAIL_SIZE + ImGui::GetStyle().FramePadding.x * 2.0f;
        const int columns =
            std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (buttonWidth + spacing)));
        ImGuiListClipper clipper;
        clipper.Begin((spriteCount + columns - 1) / columns);
        while (clipper.Step())
        {
            for (int index = clipper.DisplayStart * columns;
                 index < std::min(clipper.DisplayEnd * columns, spriteCount); ++index)
            {
                const quark::SSprite sprite = quark::CSpriteSystem::Get().GetSprite(path, index);
                const ImTextureID textureId = QcImGuiGetTextureId(&sprite.m_Texture);
                if (textureId == ImTextureID_Invalid)
                {
                    continue;
                }
                if (index % columns != 0)
                {
                    ImGui::SameLine();
                }
                const ImVec2 uvMin(sprite.m_Source.x / static_cast<float>(sprite.m_Texture.width),
                                   sprite.m_Source.y / static_cast<float>(sprite.m_Texture.height));
                const ImVec2 uvMax(uvMin.x + sprite.m_Source.width / static_cast<float>(sprite.m_Texture.width),
                                   uvMin.y + sprite.m_Source.height / static_cast<float>(sprite.m_Texture.height));
                ImGui::PushID(index);
                const bool isSelected = index == selectedIndex;
                if (isSelected)
                {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
                }
                if (ImGui::ImageButton("##sprite", ImTextureRef(textureId), ImVec2(THUMBNAIL_SIZE, THUMBNAIL_SIZE),
                                       uvMin, uvMax) &&
                    !isSelected)
                {
                    selectedIndex = index;
                    changed = true;
                }
                if (isSelected)
                {
                    ImGui::PopStyleColor();
                    ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                        ImGui::GetColorU32(ImGuiCol_CheckMark), 0.0f, 2.0f);
                }
                ImGui::SetItemTooltip("%d", index);
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        return changed;
    }

    bool TileSpriteThumbnail(const char* pId, const quark::SSprite& sprite, float size, int transform = 0)
    {
        const ImTextureID textureId = sprite.m_IsValid ? QcImGuiGetTextureId(&sprite.m_Texture) : ImTextureID_Invalid;
        const ImVec2 padding = ImGui::GetStyle().FramePadding;
        const bool pressed = ImGui::Button(pId, ImVec2(size + padding.x * 2.0f, size + padding.y * 2.0f));
        if (textureId == ImTextureID_Invalid)
        {
            return pressed;
        }
        const float width = static_cast<float>(sprite.m_Texture.width);
        const float height = static_cast<float>(sprite.m_Texture.height);
        float left = sprite.m_Source.x / width;
        float right = left + sprite.m_Source.width / width;
        float top = sprite.m_Source.y / height;
        float bottom = top + sprite.m_Source.height / height;
        if ((transform & quark::tilemaps::TRANSFORM_FLIP_X) != 0)
        {
            std::swap(left, right);
        }
        if ((transform & quark::tilemaps::TRANSFORM_FLIP_Y) != 0)
        {
            std::swap(top, bottom);
        }
        const std::array<ImVec2, 4> aTexCoords = { ImVec2(left, bottom), ImVec2(right, bottom), ImVec2(right, top),
                                                   ImVec2(left, top) };
        const ImVec2 min(ImGui::GetItemRectMin().x + padding.x, ImGui::GetItemRectMin().y + padding.y);
        const ImVec2 max(min.x + size, min.y + size);
        const std::array<ImVec2, 4> aCorners = { ImVec2(min.x, max.y), ImVec2(max.x, max.y), ImVec2(max.x, min.y),
                                                 ImVec2(min.x, min.y) };
        const size_t rotation = static_cast<size_t>(quark::tilemaps::GetRotation(transform));
        std::array<ImVec2, 4> aUv;
        for (size_t corner = 0; corner < aUv.size(); ++corner)
        {
            aUv[(corner + rotation) % aUv.size()] = aTexCoords[corner];
        }
        ImGui::GetWindowDrawList()->AddImageQuad(ImTextureRef(textureId), aCorners[3], aCorners[2], aCorners[1],
                                                 aCorners[0], aUv[3], aUv[2], aUv[1], aUv[0]);
        return pressed;
    }

    bool DrawTileTransformButtons(int& transform, float width)
    {
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float buttonWidth = width > 0.0f ? std::floor((width - spacing * 3.0f) / 4.0f) : 0.0f;
        const int previous = transform;
        if (ImGui::Button(lang.Word("rot_l"), ImVec2(buttonWidth, 0.0f)))
        {
            transform = quark::tilemaps::RotateTransform(transform, 1);
        }
        ImGui::SetItemTooltip("%s", lang.Word("rotate_90_degrees_counterclockwise"));
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button(lang.Word("rot_r"), ImVec2(buttonWidth, 0.0f)))
        {
            transform = quark::tilemaps::RotateTransform(transform, -1);
        }
        ImGui::SetItemTooltip("%s", lang.Word("rotate_90_degrees_clockwise"));
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button(lang.Word("flip_x"), ImVec2(buttonWidth, 0.0f)))
        {
            transform = quark::tilemaps::FlipTransform(transform, true);
        }
        ImGui::SetItemTooltip("%s", lang.Word("mirror_horizontally_shift"));
        ImGui::SameLine(0.0f, spacing);
        if (ImGui::Button(lang.Word("flip_y"), ImVec2(buttonWidth, 0.0f)))
        {
            transform = quark::tilemaps::FlipTransform(transform, false);
        }
        ImGui::SetItemTooltip("%s", lang.Word("mirror_vertically_shift"));
        return transform != previous;
    }

    std::string TilesetLabel(const CTilemapComponent& tilemap, int tileset)
    {
        const std::string& path = tilemap.m_vTilesets[static_cast<size_t>(tileset)];
        const std::string name =
            path.empty() ? std::string(lang.Word("none")) : std::filesystem::path(path).stem().string();
        return std::to_string(tileset + 1) + ": " + name;
    }

    bool TileSpriteField(const char* pId, const CTilemapComponent& tilemap, quark::STileSprite& sprite, float size)
    {
        constexpr float POPUP_WIDTH = 320.0f;
        ImGui::PushID(pId);
        if (TileSpriteThumbnail("##sprite", CTilemapBrush::GetTileSprite(tilemap, sprite), size, sprite.m_Transform))
        {
            ImGui::OpenPopup("##TileSpritePopup");
        }
        ImGui::SetItemTooltip("%s", lang.Word("click_to_choose_the_sprite_rotation_and"));
        bool changed = false;
        ImGui::SetNextWindowSize(ImVec2(POPUP_WIDTH, 0.0f));
        if (ImGui::BeginPopup("##TileSpritePopup"))
        {
            const int tilesetCount = static_cast<int>(tilemap.m_vTilesets.size());
            if (tilesetCount == 0)
            {
                ImGui::TextDisabled("%s", lang.Word("add_a_tileset_first"));
            }
            else
            {
                int tileset = std::clamp(sprite.m_Tileset, 0, tilesetCount - 1);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##Tileset", TilesetLabel(tilemap, tileset).c_str()))
                {
                    for (int i = 0; i < tilesetCount; ++i)
                    {
                        if (ImGui::Selectable(TilesetLabel(tilemap, i).c_str(), i == tileset))
                        {
                            tileset = i;
                        }
                    }
                    ImGui::EndCombo();
                }
                const std::string& path = tilemap.m_vTilesets[static_cast<size_t>(tileset)];
                const int spriteCount = quark::CSpriteSystem::Get().GetSpriteCount(path);
                changed |= DrawTileTransformButtons(sprite.m_Transform, ImGui::GetContentRegionAvail().x);
                int index = tileset == sprite.m_Tileset ? sprite.m_Sprite : -1;
                if (spriteCount > 0 && DrawSpriteSheetPicker(path, index, spriteCount))
                {
                    sprite = { tileset, index, sprite.m_Transform };
                    changed = true;
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }
        ImGui::PopID();
        return changed;
    }

    bool DrawNeighborGrid(const CTilemapComponent& tilemap, quark::STileRule& rule, float cellSize)
    {
        constexpr int CENTER_CELL = 4;
        const ImVec4 thisColor(0.45f, 0.9f, 0.45f, 1.0f);
        const ImVec4 notThisColor(1.0f, 0.4f, 0.4f, 1.0f);
        const float spacing = 2.0f;
        bool changed = false;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(spacing, spacing));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
        ImGui::BeginGroup();
        int neighbor = 0;
        for (int cell = 0; cell < quark::tilemaps::BLOCK_SIZE * quark::tilemaps::BLOCK_SIZE; ++cell)
        {
            if (cell % quark::tilemaps::BLOCK_SIZE != 0)
            {
                ImGui::SameLine();
            }
            ImGui::PushID(cell);
            if (cell == CENTER_CELL)
            {
                changed |= TileSpriteField("##output", tilemap, rule.m_Sprite, cellSize);
                ImGui::PopID();
                continue;
            }
            quark::ETileNeighbor& state = rule.m_aNeighbors[static_cast<size_t>(neighbor++)];
            const char* pLabel = state == quark::ETileNeighbor::SAME ? "+"
                : state == quark::ETileNeighbor::NOT_SAME            ? "x"
                                                                     : "";
            ImGui::PushStyleColor(ImGuiCol_Text, state == quark::ETileNeighbor::SAME ? thisColor : notThisColor);
            if (ImGui::Button(pLabel, ImVec2(cellSize, cellSize)))
            {
                state = static_cast<quark::ETileNeighbor>((static_cast<int>(state) + 1) % 3);
                changed = true;
            }
            ImGui::PopStyleColor();
            ImGui::SetItemTooltip("%s", lang.Word("empty_any_neighbor_same_rule_tile_x_anyt"));
            ImGui::PopID();
        }
        ImGui::EndGroup();
        ImGui::PopStyleVar(2);
        return changed;
    }

    bool DrawRuleTemplatePopup(CEditor& editor, CTilemapComponent& tilemap, quark::SRuleTile& ruleTile)
    {
        constexpr float POPUP_WIDTH = 340.0f;
        STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
        bool changed = false;
        ImGui::SetNextWindowSize(ImVec2(POPUP_WIDTH, 0.0f));
        if (!ImGui::BeginPopup("##RuleTemplate"))
        {
            return false;
        }
        const int tilesetCount = static_cast<int>(tilemap.m_vTilesets.size());
        if (tilesetCount == 0)
        {
            ImGui::TextDisabled("%s", lang.Word("add_a_tileset_first"));
            ImGui::EndPopup();
            return false;
        }
        ImGui::TextWrapped("%s", lang.Word("pick_the_top_left_tile_of_a_3x3_block_co"));
        ImGui::Checkbox(lang.Word("inner_corners"), &state.m_RuleTemplateInnerCorners);
        ImGui::SetItemTooltip("%s", lang.Word("rule_template_inner_corners_hint"));
        state.m_RuleTemplateTileset = std::clamp(state.m_RuleTemplateTileset, 0, tilesetCount - 1);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##TemplateTileset", TilesetLabel(tilemap, state.m_RuleTemplateTileset).c_str()))
        {
            for (int i = 0; i < tilesetCount; ++i)
            {
                if (ImGui::Selectable(TilesetLabel(tilemap, i).c_str(), i == state.m_RuleTemplateTileset))
                {
                    state.m_RuleTemplateTileset = i;
                }
            }
            ImGui::EndCombo();
        }
        const std::string& path = tilemap.m_vTilesets[static_cast<size_t>(state.m_RuleTemplateTileset)];
        const int spriteCount = quark::CSpriteSystem::Get().GetSpriteCount(path);
        const int columns = quark::CSpriteSystem::Get().GetSheetColumns(path);
        if (spriteCount > 0)
        {
            DrawSpriteSheetPicker(path, state.m_RuleTemplateSprite, spriteCount);
        }
        const bool canMake = quark::tilemaps::CanMakeBlockRules(state.m_RuleTemplateSprite, columns, spriteCount,
                                                                state.m_RuleTemplateInnerCorners);
        if (!canMake)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1.0f), "%s",
                               state.m_RuleTemplateInnerCorners ? lang.Word("a_3x3_block_and_the_2x2_inner_corners_do")
                                                                : lang.Word("a_3x3_block_does_not_fit_from_this_tile"));
        }
        ImGui::BeginDisabled(!canMake);
        if (ImGui::Button(lang.Word("generate_rules"), ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
        {
            editor.SaveState();
            ruleTile = quark::tilemaps::MakeBlockRuleTile(ruleTile.m_Name, state.m_RuleTemplateTileset,
                                                          state.m_RuleTemplateSprite, columns,
                                                          state.m_RuleTemplateInnerCorners);
            changed = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
        return changed;
    }

    bool DrawRuleTileEditor(CEditor& editor, CTilemapComponent& tilemap, quark::SRuleTile& ruleTile)
    {
        constexpr float CELL_SIZE = 22.0f;
        bool changed = false;
        std::array<char, 64> aName = {};
        ruleTile.m_Name.copy(aName.data(), aName.size() - 1);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputTextWithHint("##RuleTileName", lang.Word("name"), aName.data(), aName.size()))
        {
            ruleTile.m_Name = aName.data();
            editor.m_SceneDirty = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(lang.Word("default_sprite"));
        ImGui::SameLine();
        quark::STileSprite defaultSprite = ruleTile.m_Default;
        if (TileSpriteField("##Default", tilemap, defaultSprite, CELL_SIZE))
        {
            editor.SaveState();
            ruleTile.m_Default = defaultSprite;
            changed = true;
        }
        ImGui::SameLine();
        if (ImGui::Button(lang.Word("n3x3_template")))
        {
            ImGui::OpenPopup("##RuleTemplate");
        }
        changed |= DrawRuleTemplatePopup(editor, tilemap, ruleTile);
        ImGui::TextDisabled("%s", lang.Word("rules_are_checked_from_the_top_the_first"));
        int movedRule = -1;
        int moveTarget = -1;
        int removedRule = -1;
        const int ruleCount = static_cast<int>(ruleTile.m_vRules.size());
        for (int i = 0; i < ruleCount; ++i)
        {
            ImGui::PushID(i);
            ImGui::Separator();
            quark::STileRule rule = ruleTile.m_vRules[static_cast<size_t>(i)];
            if (DrawNeighborGrid(tilemap, rule, CELL_SIZE))
            {
                editor.SaveState();
                ruleTile.m_vRules[static_cast<size_t>(i)] = rule;
                changed = true;
            }
            ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::BeginDisabled(i == 0);
            if (ImGui::ArrowButton("##up", ImGuiDir_Up))
            {
                movedRule = i;
                moveTarget = i - 1;
            }
            ImGui::EndDisabled();
            ImGui::BeginDisabled(i + 1 == ruleCount);
            if (ImGui::ArrowButton("##down", ImGuiDir_Down))
            {
                movedRule = i;
                moveTarget = i + 1;
            }
            ImGui::EndDisabled();
            if (ImGui::Button("-", ImVec2(ImGui::GetFrameHeight(), 0.0f)))
            {
                removedRule = i;
            }
            ImGui::EndGroup();
            ImGui::PopID();
        }
        if (movedRule >= 0)
        {
            editor.SaveState();
            std::swap(ruleTile.m_vRules[static_cast<size_t>(movedRule)],
                      ruleTile.m_vRules[static_cast<size_t>(moveTarget)]);
            changed = true;
        }
        if (removedRule >= 0)
        {
            editor.SaveState();
            ruleTile.m_vRules.erase(ruleTile.m_vRules.begin() + removedRule);
            changed = true;
        }
        if (ImGui::Button(lang.Word("add_rule"), ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
        {
            editor.SaveState();
            quark::STileRule rule;
            rule.m_Sprite = ruleTile.m_Default;
            ruleTile.m_vRules.push_back(rule);
            changed = true;
        }
        return changed;
    }

    void DrawRuleTilePalette(CEditor& editor, const CEntity& entity, CTilemapComponent& tilemap, SPropertyGrid& grid)
    {
        constexpr float THUMBNAIL_SIZE = 36.0f;
        STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
        const int ruleTileCount = static_cast<int>(tilemap.m_vRuleTiles.size());
        if (ruleTileCount == 0)
        {
            ImGui::TextDisabled("%s", lang.Word("no_rule_tiles_yet"));
        }
        const float buttonWidth = THUMBNAIL_SIZE + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float itemSpacing = ImGui::GetStyle().ItemSpacing.x;
        const int columns = std::max(
            1, static_cast<int>((ImGui::GetContentRegionAvail().x + itemSpacing) / (buttonWidth + itemSpacing)));
        for (int i = 0; i < ruleTileCount; ++i)
        {
            if (i % columns != 0)
            {
                ImGui::SameLine();
            }
            ImGui::PushID(i);
            const quark::SRuleTile& ruleTile = tilemap.m_vRuleTiles[static_cast<size_t>(i)];
            const bool isSelected = state.m_Brush.m_RuleTile == i;
            if (TileSpriteThumbnail("##rule", CTilemapBrush::GetTileSprite(tilemap, ruleTile.m_Default), THUMBNAIL_SIZE,
                                    ruleTile.m_Default.m_Transform))
            {
                state.m_Brush = { ruleTile.m_Default, i };
                state.m_SelectedRuleTile = i;
                if (editor.m_Scene2DMode && !editor.m_IsPlaying && state.m_EntityId != entity.m_Id)
                {
                    CTilemapBrush::Start(editor, entity, ETilemapTool::PAINT);
                }
            }
            if (isSelected)
            {
                ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                    ImGui::GetColorU32(ImGuiCol_CheckMark), 0.0f, 2.0f);
            }
            ImGui::SetItemTooltip("%s", ruleTile.m_Name.c_str());
            ImGui::PopID();
        }
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float halfWidth = std::floor((ImGui::GetContentRegionAvail().x - spacing) * 0.5f);
        if (ImGui::Button(lang.Word("add_rule_tile"), ImVec2(halfWidth, 0.0f)))
        {
            editor.SaveState();
            quark::SRuleTile ruleTile;
            ruleTile.m_Name = "Rule Tile " + std::to_string(ruleTileCount + 1);
            tilemap.m_vRuleTiles.push_back(ruleTile);
            state.m_SelectedRuleTile = ruleTileCount;
            grid.m_Changed = true;
        }
        ImGui::SameLine(0.0f, spacing);
        const bool hasSelection = state.m_SelectedRuleTile >= 0 && state.m_SelectedRuleTile < ruleTileCount;
        ImGui::BeginDisabled(!hasSelection);
        if (ImGui::Button(lang.Word("remove_rule_tile"), ImVec2(halfWidth, 0.0f)))
        {
            editor.SaveState();
            tilemap.RemoveRuleTile(state.m_SelectedRuleTile);
            if (state.m_Brush.m_RuleTile >= state.m_SelectedRuleTile)
            {
                state.m_Brush.m_RuleTile = quark::tilemaps::NO_RULE_TILE;
            }
            state.m_SelectedRuleTile = -1;
            grid.m_Changed = true;
        }
        ImGui::EndDisabled();
        if (state.m_SelectedRuleTile >= 0 && state.m_SelectedRuleTile < static_cast<int>(tilemap.m_vRuleTiles.size()))
        {
            ImGui::SeparatorText(lang.Word("rule_tile"));
            ImGui::PushID(state.m_SelectedRuleTile);
            if (DrawRuleTileEditor(editor, tilemap,
                                   tilemap.m_vRuleTiles[static_cast<size_t>(state.m_SelectedRuleTile)]))
            {
                tilemap.RefreshRuleTiles();
                grid.m_Changed = true;
            }
            ImGui::PopID();
        }
    }

    bool DrawTileAnimationFrames(const CTilemapComponent& tilemap, quark::STileAnimation& animation, float size)
    {
        bool custom = !animation.m_vFrames.empty();
        bool changed = false;
        if (ImGui::Checkbox(lang.Word("custom_frames"), &custom))
        {
            animation.m_vFrames.clear();
            const int length = std::max(animation.m_FrameCount, 1);
            for (int frame = 0; custom && frame < length; ++frame)
            {
                animation.m_vFrames.push_back(animation.m_First.m_Sprite + frame);
            }
            changed = true;
        }
        ImGui::SetItemTooltip("%s", lang.Word("play_any_sprites_of_the_first_sprite_s_t"));
        if (!custom)
        {
            return changed;
        }
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float buttonWidth = size + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        int removed = -1;
        for (size_t frame = 0; frame < animation.m_vFrames.size(); ++frame)
        {
            ImGui::PushID(static_cast<int>(frame));
            quark::STileSprite sprite = { animation.m_First.m_Tileset, animation.m_vFrames[frame] };
            if (TileSpriteField("##frame", tilemap, sprite, size))
            {
                animation.m_vFrames[frame] = sprite.m_Sprite;
                changed = true;
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && animation.m_vFrames.size() > 1)
            {
                removed = static_cast<int>(frame);
            }
            ImGui::PopID();
            if (ImGui::GetItemRectMax().x + spacing + buttonWidth <= right)
            {
                ImGui::SameLine(0.0f, spacing);
            }
        }
        if (removed >= 0)
        {
            animation.m_vFrames.erase(animation.m_vFrames.begin() + removed);
            changed = true;
        }
        ImGui::BeginDisabled(animation.m_vFrames.size() >= static_cast<size_t>(quark::tilemaps::MAX_ANIMATION_FRAMES));
        if (ImGui::Button("+", ImVec2(buttonWidth, buttonWidth)))
        {
            animation.m_vFrames.push_back(animation.m_vFrames.back() + 1);
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("%s", lang.Word("add_a_frame_right_click_a_frame_to_remov"));
        return changed;
    }

    void DrawTileAnimations(CEditor& editor, CTilemapComponent& tilemap, SPropertyGrid& grid)
    {
        constexpr float THUMBNAIL_SIZE = 22.0f;
        if (!ImGui::CollapsingHeader(lang.Word("animated_tiles")))
        {
            return;
        }
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", lang.Word("tiles_with_the_first_sprite_play_the_nex"));
        ImGui::PopTextWrapPos();
        int removed = -1;
        for (int i = 0; i < static_cast<int>(tilemap.m_vAnimations.size()); ++i)
        {
            ImGui::PushID(i);
            quark::STileAnimation animation = tilemap.m_vAnimations[static_cast<size_t>(i)];
            bool spriteChanged = TileSpriteField("##first", tilemap, animation.m_First, THUMBNAIL_SIZE);
            bool changed = false;
            const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
            const float fieldWidth =
                std::floor((ImGui::GetContentRegionAvail().x - THUMBNAIL_SIZE - ImGui::GetFrameHeight() -
                            ImGui::GetStyle().FramePadding.x * 2.0f - spacing * 3.0f) *
                           0.5f);
            ImGui::SameLine(0.0f, spacing);
            ImGui::SetNextItemWidth(fieldWidth);
            ImGui::BeginDisabled(!animation.m_vFrames.empty());
            int frameCount = quark::tilemaps::GetAnimationLength(animation);
            if (ImGui::DragInt("##frames", &frameCount, 0.1f, 1, quark::tilemaps::MAX_ANIMATION_FRAMES, "%d frames"))
            {
                animation.m_FrameCount = frameCount;
                changed = true;
            }
            const bool framesActivated = ImGui::IsItemActivated();
            ImGui::EndDisabled();
            ImGui::SameLine(0.0f, spacing);
            ImGui::SetNextItemWidth(fieldWidth);
            changed |= ImGui::DragFloat("##fps", &animation.m_FramesPerSecond, 0.1f, quark::tilemaps::MIN_ANIMATION_FPS,
                                        quark::tilemaps::MAX_ANIMATION_FPS, "%.1f fps");
            if (framesActivated || ImGui::IsItemActivated())
            {
                editor.SaveState();
            }
            ImGui::SameLine(0.0f, spacing);
            if (ImGui::Button("-", ImVec2(ImGui::GetFrameHeight(), 0.0f)))
            {
                removed = i;
            }
            spriteChanged |= DrawTileAnimationFrames(tilemap, animation, THUMBNAIL_SIZE);
            if (spriteChanged)
            {
                editor.SaveState();
            }
            if (changed || spriteChanged)
            {
                tilemap.m_vAnimations[static_cast<size_t>(i)] = quark::tilemaps::ClampAnimation(animation);
                grid.m_Changed = true;
            }
            ImGui::PopID();
        }
        if (removed >= 0)
        {
            editor.SaveState();
            tilemap.m_vAnimations.erase(tilemap.m_vAnimations.begin() + removed);
            grid.m_Changed = true;
        }
        ImGui::BeginDisabled(tilemap.m_vTilesets.empty());
        if (ImGui::Button(lang.Word("add_animated_tile"), ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
        {
            editor.SaveState();
            quark::STileAnimation animation;
            const quark::STile& brush = editor.m_Ui.m_TilemapEdit.m_Brush;
            animation.m_First = brush.IsRuleTile() ? quark::STileSprite{} : brush.m_Sprite;
            tilemap.m_vAnimations.push_back(quark::tilemaps::ClampAnimation(animation));
            grid.m_Changed = true;
        }
        ImGui::EndDisabled();
    }

    const char* const A_ANIMATOR_PARAMETER_TYPE_KEYS[] = { "float", "int", "bool", "trigger" };
    const char* const A_ANIMATOR_CONDITION_MODE_KEYS[] = { "if", "if_not", "greater", "less", "equals", "not_equal" };

    std::string AnimatorClipLabel(const quark::SAnimatorController& controller, int clip)
    {
        if (clip == quark::animator::ANY_STATE)
        {
            return lang.Word("any_state");
        }
        return clip >= 0 && clip < static_cast<int>(controller.m_vClips.size())
            ? controller.m_vClips[static_cast<size_t>(clip)].m_Name
            : lang.Word("none");
    }

    bool AnimatorClipCombo(const char* pId, const quark::SAnimatorController& controller, int& clip, bool allowAny)
    {
        bool changed = false;
        if (ImGui::BeginCombo(pId, AnimatorClipLabel(controller, clip).c_str()))
        {
            for (int i = allowAny ? quark::animator::ANY_STATE : 0; i < static_cast<int>(controller.m_vClips.size());
                 ++i)
            {
                ImGui::PushID(i);
                if (ImGui::Selectable(AnimatorClipLabel(controller, i).c_str(), i == clip))
                {
                    clip = i;
                    changed = true;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        return changed;
    }

    bool AnimatorInputText(const char* pId, std::string& value)
    {
        std::array<char, 128> aBuffer = {};
        const size_t copied = value.copy(aBuffer.data(), aBuffer.size() - 1);
        aBuffer[copied] = '\0';
        if (!ImGui::InputText(pId, aBuffer.data(), aBuffer.size()))
        {
            return false;
        }
        value = aBuffer.data();
        return true;
    }

    std::string UniqueAnimatorName(const char* pBase, int count,
                                   const std::function<bool(const std::string&)>& fnIsTaken)
    {
        for (int i = count + 1;; ++i)
        {
            std::string name = std::string(pBase) + " " + std::to_string(i);
            if (!fnIsTaken(name))
            {
                return name;
            }
        }
    }

    bool DrawAnimationClipFrames(const std::string& sheet, quark::SAnimationClip& clip)
    {
        constexpr float THUMBNAIL_SIZE = 28.0f;
        constexpr float POPUP_WIDTH = 320.0f;
        bool changed = false;
        const int spriteCount = quark::CSpriteSystem::Get().GetSpriteCount(sheet);
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float buttonWidth = THUMBNAIL_SIZE + ImGui::GetStyle().FramePadding.x * 2.0f;
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
        int removed = -1;
        for (size_t frame = 0; frame < clip.m_vFrames.size(); ++frame)
        {
            ImGui::PushID(static_cast<int>(frame));
            const quark::SSprite sprite = quark::CSpriteSystem::Get().GetSprite(sheet, clip.m_vFrames[frame]);
            if (TileSpriteThumbnail("##frame", sprite, THUMBNAIL_SIZE))
            {
                ImGui::OpenPopup("##FramePicker");
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && clip.m_vFrames.size() > 1)
            {
                removed = static_cast<int>(frame);
            }
            ImGui::SetItemTooltip(lang.Word("frame_n_sprite_n_click_to_change_right_c"), static_cast<int>(frame),
                                  clip.m_vFrames[frame]);
            ImGui::SetNextWindowSize(ImVec2(POPUP_WIDTH, 0.0f));
            if (ImGui::BeginPopup("##FramePicker"))
            {
                int index = clip.m_vFrames[frame];
                if (spriteCount <= 0)
                {
                    ImGui::TextDisabled("%s", lang.Word("pick_a_sliced_sprite_first"));
                }
                else if (DrawSpriteSheetPicker(sheet, index, spriteCount))
                {
                    clip.m_vFrames[frame] = index;
                    changed = true;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }
            ImGui::PopID();
            if (ImGui::GetItemRectMax().x + spacing + buttonWidth <= right)
            {
                ImGui::SameLine(0.0f, spacing);
            }
        }
        if (removed >= 0)
        {
            clip.m_vFrames.erase(clip.m_vFrames.begin() + removed);
            changed = true;
        }
        ImGui::BeginDisabled(clip.m_vFrames.size() >= static_cast<size_t>(quark::animator::MAX_FRAMES));
        if (ImGui::Button("+", ImVec2(buttonWidth, buttonWidth)))
        {
            const int next = clip.m_vFrames.empty() ? 0 : clip.m_vFrames.back() + 1;
            clip.m_vFrames.push_back(spriteCount > 0 && next >= spriteCount ? 0 : next);
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("%s", lang.Word("add_the_next_sprite_of_the_sheet"));
        ImGui::BeginDisabled(spriteCount <= 0);
        if (ImGui::Button(lang.Word("use_all_sprites"), ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
        {
            clip.m_vFrames.clear();
            for (int i = 0; i < std::min(spriteCount, quark::animator::MAX_FRAMES); ++i)
            {
                clip.m_vFrames.push_back(i);
            }
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("%s", lang.Word("play_every_sprite_of_the_sheet_in_order"));
        return changed;
    }

    void DrawAnimatorParameters(quark::SAnimatorController& controller)
    {
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float removeWidth = ImGui::GetFrameHeight();
        int removed = -1;
        for (int i = 0; i < static_cast<int>(controller.m_vParameters.size()); ++i)
        {
            ImGui::PushID(i);
            const float width = ImGui::GetContentRegionAvail().x - removeWidth - spacing * 3.0f;
            quark::SAnimatorParameter& parameter = controller.m_vParameters[static_cast<size_t>(i)];
            std::string name = parameter.m_Name;
            ImGui::SetNextItemWidth(std::floor(width * 0.45f));
            if (AnimatorInputText("##name", name))
            {
                quark::animator::RenameParameter(controller, i, name);
            }
            ImGui::SameLine(0.0f, spacing);
            ImGui::SetNextItemWidth(std::floor(width * 0.3f));
            if (ImGui::BeginCombo("##type",
                                  lang.Word(A_ANIMATOR_PARAMETER_TYPE_KEYS[static_cast<int>(parameter.m_Type)])))
            {
                for (int type = 0; type < IM_ARRAYSIZE(A_ANIMATOR_PARAMETER_TYPE_KEYS); ++type)
                {
                    const auto candidate = static_cast<quark::EAnimatorParameterType>(type);
                    if (ImGui::Selectable(lang.Word(A_ANIMATOR_PARAMETER_TYPE_KEYS[type]),
                                          candidate == parameter.m_Type) &&
                        candidate != parameter.m_Type)
                    {
                        parameter.m_Type = candidate;
                        parameter.m_Default = 0.0f;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine(0.0f, spacing);
            ImGui::SetNextItemWidth(std::floor(width * 0.25f));
            switch (parameter.m_Type)
            {
                case quark::EAnimatorParameterType::FLOAT:
                    ImGui::DragFloat("##default", &parameter.m_Default, 0.05f, 0.0f, 0.0f, "%.2f");
                    break;
                case quark::EAnimatorParameterType::INT:
                {
                    int value = static_cast<int>(std::round(parameter.m_Default));
                    if (ImGui::DragInt("##default", &value, 0.1f))
                    {
                        parameter.m_Default = static_cast<float>(value);
                    }
                    break;
                }
                case quark::EAnimatorParameterType::BOOL:
                {
                    bool value = parameter.m_Default != 0.0f;
                    if (ImGui::Checkbox("##default", &value))
                    {
                        parameter.m_Default = value ? 1.0f : 0.0f;
                    }
                    break;
                }
                case quark::EAnimatorParameterType::TRIGGER:
                    ImGui::Dummy(ImVec2(std::floor(width * 0.25f), ImGui::GetFrameHeight()));
                    break;
            }
            ImGui::SameLine(0.0f, spacing);
            if (ImGui::Button("-", ImVec2(removeWidth, 0.0f)))
            {
                removed = i;
            }
            ImGui::PopID();
        }
        if (removed >= 0)
        {
            quark::animator::RemoveParameter(controller, removed);
        }
        ImGui::BeginDisabled(controller.m_vParameters.size() >= static_cast<size_t>(quark::animator::MAX_PARAMETERS));
        if (ImGui::Button(lang.Word("add_parameter"), ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
        {
            quark::SAnimatorParameter parameter;
            parameter.m_Name = UniqueAnimatorName("Parameter", static_cast<int>(controller.m_vParameters.size()),
                                                  [&controller](const std::string& candidate)
                                                  {
                                                      return quark::animator::FindParameter(controller, candidate) >= 0;
                                                  });
            controller.m_vParameters.push_back(std::move(parameter));
        }
        ImGui::EndDisabled();
    }

    bool IsConditionModeAllowed(quark::EAnimatorParameterType type, quark::EAnimatorConditionMode mode)
    {
        switch (type)
        {
            case quark::EAnimatorParameterType::BOOL:
            case quark::EAnimatorParameterType::TRIGGER:
                return mode == quark::EAnimatorConditionMode::IF || mode == quark::EAnimatorConditionMode::IF_NOT;
            case quark::EAnimatorParameterType::FLOAT:
                return mode == quark::EAnimatorConditionMode::GREATER || mode == quark::EAnimatorConditionMode::LESS;
            case quark::EAnimatorParameterType::INT:
                return mode != quark::EAnimatorConditionMode::IF && mode != quark::EAnimatorConditionMode::IF_NOT;
        }
        return false;
    }

    quark::EAnimatorConditionMode DefaultConditionMode(quark::EAnimatorParameterType type)
    {
        return type == quark::EAnimatorParameterType::BOOL || type == quark::EAnimatorParameterType::TRIGGER
            ? quark::EAnimatorConditionMode::IF
            : quark::EAnimatorConditionMode::GREATER;
    }

    void DrawAnimatorCondition(const quark::SAnimatorController& controller, quark::SAnimatorCondition& condition,
                               bool& remove)
    {
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float removeWidth = ImGui::GetFrameHeight();
        const float width = ImGui::GetContentRegionAvail().x - removeWidth - spacing * 3.0f;
        const int parameter = quark::animator::FindParameter(controller, condition.m_Parameter);
        const quark::EAnimatorParameterType type = parameter >= 0
            ? controller.m_vParameters[static_cast<size_t>(parameter)].m_Type
            : quark::EAnimatorParameterType::BOOL;
        ImGui::SetNextItemWidth(std::floor(width * 0.4f));
        if (ImGui::BeginCombo("##parameter", parameter >= 0 ? condition.m_Parameter.c_str() : lang.Word("none")))
        {
            for (size_t i = 0; i < controller.m_vParameters.size(); ++i)
            {
                ImGui::PushID(static_cast<int>(i));
                const quark::SAnimatorParameter& candidate = controller.m_vParameters[i];
                if (ImGui::Selectable(candidate.m_Name.c_str(), static_cast<int>(i) == parameter))
                {
                    condition.m_Parameter = candidate.m_Name;
                    if (!IsConditionModeAllowed(candidate.m_Type, condition.m_Mode))
                    {
                        condition.m_Mode = DefaultConditionMode(candidate.m_Type);
                    }
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0.0f, spacing);
        ImGui::SetNextItemWidth(std::floor(width * 0.3f));
        if (ImGui::BeginCombo("##mode", lang.Word(A_ANIMATOR_CONDITION_MODE_KEYS[static_cast<int>(condition.m_Mode)])))
        {
            for (int mode = 0; mode < IM_ARRAYSIZE(A_ANIMATOR_CONDITION_MODE_KEYS); ++mode)
            {
                const auto candidate = static_cast<quark::EAnimatorConditionMode>(mode);
                if (IsConditionModeAllowed(type, candidate) &&
                    ImGui::Selectable(lang.Word(A_ANIMATOR_CONDITION_MODE_KEYS[mode]), candidate == condition.m_Mode))
                {
                    condition.m_Mode = candidate;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0.0f, spacing);
        ImGui::SetNextItemWidth(std::floor(width * 0.3f));
        if (condition.m_Mode == quark::EAnimatorConditionMode::IF ||
            condition.m_Mode == quark::EAnimatorConditionMode::IF_NOT)
        {
            ImGui::Dummy(ImVec2(std::floor(width * 0.3f), ImGui::GetFrameHeight()));
        }
        else if (type == quark::EAnimatorParameterType::INT)
        {
            int threshold = static_cast<int>(std::round(condition.m_Threshold));
            if (ImGui::DragInt("##threshold", &threshold, 0.1f))
            {
                condition.m_Threshold = static_cast<float>(threshold);
            }
        }
        else
        {
            ImGui::DragFloat("##threshold", &condition.m_Threshold, 0.05f, 0.0f, 0.0f, "%.2f");
        }
        ImGui::SameLine(0.0f, spacing);
        remove = ImGui::Button("x", ImVec2(removeWidth, 0.0f));
    }

    void DrawAnimatorTransitions(quark::SAnimatorController& controller, int selectedClip)
    {
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float removeWidth = ImGui::GetFrameHeight();
        int removed = -1;
        for (int i = 0; i < static_cast<int>(controller.m_vTransitions.size()); ++i)
        {
            ImGui::PushID(i);
            quark::SAnimatorTransition& transition = controller.m_vTransitions[static_cast<size_t>(i)];
            const float arrowWidth = ImGui::CalcTextSize("->").x;
            const float comboWidth =
                std::floor((ImGui::GetContentRegionAvail().x - arrowWidth - removeWidth - spacing * 3.0f) * 0.5f);
            ImGui::SetNextItemWidth(comboWidth);
            AnimatorClipCombo("##from", controller, transition.m_From, true);
            ImGui::SameLine(0.0f, spacing);
            ImGui::TextUnformatted("->");
            ImGui::SameLine(0.0f, spacing);
            ImGui::SetNextItemWidth(comboWidth);
            AnimatorClipCombo("##to", controller, transition.m_To, false);
            ImGui::SameLine(0.0f, spacing);
            if (ImGui::Button("-", ImVec2(removeWidth, 0.0f)))
            {
                removed = i;
            }
            ImGui::Indent();
            const bool waitsForEnd = transition.m_HasExitTime || transition.m_vConditions.empty();
            ImGui::Checkbox(lang.Word("exit_time"), &transition.m_HasExitTime);
            ImGui::SetItemTooltip("%s", lang.Word("animator_exit_time_hint"));
            ImGui::SameLine(0.0f, spacing);
            ImGui::BeginDisabled(!waitsForEnd);
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::DragFloat("##exit", &transition.m_ExitTime, 0.01f, 0.0f, 1000.0f, "%.2f");
            ImGui::EndDisabled();
            int removedCondition = -1;
            for (int c = 0; c < static_cast<int>(transition.m_vConditions.size()); ++c)
            {
                ImGui::PushID(c);
                bool remove = false;
                DrawAnimatorCondition(controller, transition.m_vConditions[static_cast<size_t>(c)], remove);
                removedCondition = remove ? c : removedCondition;
                ImGui::PopID();
            }
            if (removedCondition >= 0)
            {
                transition.m_vConditions.erase(transition.m_vConditions.begin() + removedCondition);
            }
            ImGui::BeginDisabled(controller.m_vParameters.empty() ||
                                 transition.m_vConditions.size() >=
                                     static_cast<size_t>(quark::animator::MAX_CONDITIONS));
            if (ImGui::SmallButton(lang.Word("add_condition")))
            {
                const quark::SAnimatorParameter& first = controller.m_vParameters.front();
                transition.m_vConditions.push_back({ first.m_Name, DefaultConditionMode(first.m_Type), 0.0f });
            }
            ImGui::EndDisabled();
            ImGui::Unindent();
            ImGui::Separator();
            ImGui::PopID();
        }
        if (removed >= 0)
        {
            controller.m_vTransitions.erase(controller.m_vTransitions.begin() + removed);
        }
        ImGui::BeginDisabled(controller.m_vClips.empty() ||
                             controller.m_vTransitions.size() >= static_cast<size_t>(quark::animator::MAX_TRANSITIONS));
        if (ImGui::Button(lang.Word("add_transition"), ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
        {
            quark::SAnimatorTransition transition;
            transition.m_From = selectedClip;
            transition.m_To = controller.m_vClips.size() > 1 && selectedClip == 0 ? 1 : 0;
            controller.m_vTransitions.push_back(std::move(transition));
        }
        ImGui::EndDisabled();
    }

    void DrawTilePalette(CEditor& editor, const CEntity& entity, CTilemapComponent& tilemap, SPropertyGrid& grid)
    {
        struct SToolButton
        {
            ETilemapTool m_Tool;
            const char* m_pLabel;
            const char* m_pTooltip;
        };
        const SToolButton aTools[] = {
            { ETilemapTool::PAINT, "Paint", "Paint tiles with the selected tile. Hold Shift to erase." },
            { ETilemapTool::BOX, "Box", "Fill a rectangle with the selected tile. Hold Shift to erase." },
            { ETilemapTool::FILL, "Fill", "Fill the connected area under the cursor. Hold Shift to erase it." },
            { ETilemapTool::ERASE, "Erase", "Erase tiles." },
            { ETilemapTool::PICK, "Pick", "Pick a tile from the Scene view." },
        };
        STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
        const bool isEditing = state.m_Tool != ETilemapTool::NONE && state.m_EntityId == entity.m_Id;
        ImGui::SeparatorText(lang.Word("tile_palette"));
        const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const float toolCount = static_cast<float>(IM_ARRAYSIZE(aTools));
        const float buttonWidth =
            std::floor((ImGui::GetContentRegionAvail().x - spacing * (toolCount - 1.0f)) / toolCount);
        ImGui::BeginDisabled(!editor.m_Scene2DMode || editor.m_IsPlaying);
        for (const SToolButton& tool : aTools)
        {
            if (&tool != aTools)
            {
                ImGui::SameLine(0.0f, spacing);
            }
            const bool isActive = isEditing && state.m_Tool == tool.m_Tool;
            if (isActive)
            {
                CThemeManager::PushAccentButton();
            }
            if (ImGui::Button(tool.m_pLabel, ImVec2(buttonWidth, 0.0f)))
            {
                if (isActive)
                {
                    CTilemapBrush::Stop(editor);
                }
                else
                {
                    CTilemapBrush::Start(editor, entity, tool.m_Tool);
                }
            }
            if (isActive)
            {
                CThemeManager::PopVariant();
            }
            ImGui::SetItemTooltip(lang.Word("n_esc_stops_painting"), tool.m_pTooltip);
        }
        ImGui::EndDisabled();
        if (!editor.m_Scene2DMode)
        {
            ImGui::TextDisabled("%s", lang.Word("switch_the_scene_view_to_2d_to_paint_til"));
        }
        const int tilesetCount = static_cast<int>(tilemap.m_vTilesets.size());
        state.m_PaletteSource = std::clamp(state.m_PaletteSource, 0, tilesetCount);
        ImGui::SetNextItemWidth(-FLT_MIN);
        const std::string preview = state.m_PaletteSource == tilesetCount
            ? lang.Word("rule_tiles")
            : TilesetLabel(tilemap, state.m_PaletteSource);
        if (ImGui::BeginCombo("##PaletteSource", preview.c_str()))
        {
            for (int i = 0; i < tilesetCount; ++i)
            {
                if (ImGui::Selectable(TilesetLabel(tilemap, i).c_str(), i == state.m_PaletteSource))
                {
                    state.m_PaletteSource = i;
                }
            }
            if (ImGui::Selectable(lang.Word("rule_tiles"), state.m_PaletteSource == tilesetCount))
            {
                state.m_PaletteSource = tilesetCount;
            }
            ImGui::EndCombo();
        }
        if (state.m_PaletteSource == tilesetCount)
        {
            DrawRuleTilePalette(editor, entity, tilemap, grid);
        }
        else
        {
            const std::string& path = tilemap.m_vTilesets[static_cast<size_t>(state.m_PaletteSource)];
            const int spriteCount = quark::CSpriteSystem::Get().GetSpriteCount(path);
            if (spriteCount > 0)
            {
                int tile = !state.m_Brush.IsRuleTile() && state.m_Brush.m_Sprite.m_Tileset == state.m_PaletteSource
                    ? state.m_Brush.m_Sprite.m_Sprite
                    : -1;
                int transform = state.m_Brush.IsRuleTile() ? 0 : state.m_Brush.m_Sprite.m_Transform;
                if (DrawTileTransformButtons(transform, ImGui::GetContentRegionAvail().x) &&
                    !state.m_Brush.IsRuleTile())
                {
                    state.m_Brush.m_Sprite.m_Transform = transform;
                }
                if (DrawSpriteSheetPicker(path, tile, spriteCount))
                {
                    state.m_Brush = { { state.m_PaletteSource, tile, transform }, quark::tilemaps::NO_RULE_TILE };
                    if (editor.m_Scene2DMode && !editor.m_IsPlaying &&
                        (!isEditing || state.m_Tool == ETilemapTool::ERASE || state.m_Tool == ETilemapTool::PICK))
                    {
                        CTilemapBrush::Start(editor, entity, ETilemapTool::PAINT);
                    }
                }
            }
            else if (!path.empty())
            {
                ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1.0f), lang.Word("tileset_not_found_n"), path.c_str());
            }
            else
            {
                ImGui::TextDisabled("%s", lang.Word("assign_an_image_to_this_tileset"));
            }
        }
        DrawTileAnimations(editor, tilemap, grid);
        ImGui::TextDisabled(lang.Word("tiles_n"), tilemap.m_Tiles.size());
        ImGui::BeginDisabled(tilemap.m_Tiles.empty());
        if (ImGui::Button(lang.Word("clear_all_tiles"), ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
        {
            editor.SaveState();
            tilemap.ClearTiles();
            grid.m_Changed = true;
        }
        ImGui::EndDisabled();
    }

    void DrawParticleMain(SPropertyGrid& grid, quark::SParticleMainModule& main)
    {
        using namespace quark::particles;
        if (!BeginParticleModule(grid, lang.Word("main"), nullptr, true))
        {
            return;
        }
        PropertyFloat(grid, lang.Word("duration"), main.m_Duration, 0.05f, MIN_DURATION, MAX_DURATION);
        PropertyCheckbox(grid, lang.Word("looping"), main.m_Loop);
        ImGui::BeginDisabled(!main.m_Loop);
        PropertyCheckbox(grid, lang.Word("prewarm"), main.m_Prewarm);
        ImGui::EndDisabled();
        ImGui::BeginDisabled(main.m_Loop && main.m_Prewarm);
        PropertyParticleRange(grid, lang.Word("start_delay"), main.m_StartDelay, 0.05f, 0.0f, MAX_LIFETIME);
        ImGui::EndDisabled();
        PropertyParticleRange(grid, lang.Word("start_lifetime"), main.m_StartLifetime, 0.05f, 0.0f, MAX_LIFETIME);
        PropertyParticleRange(grid, lang.Word("start_speed"), main.m_StartSpeed, 0.05f, -VALUE_LIMIT, VALUE_LIMIT);
        PropertyParticleRange(grid, lang.Word("start_size"), main.m_StartSize, 0.01f, 0.0f, VALUE_LIMIT);
        PropertyParticleRange(grid, lang.Word("start_rotation"), main.m_StartRotation, 1.0f, -VALUE_LIMIT, VALUE_LIMIT);
        PropertyParticleColor(grid, lang.Word("start_color"), main.m_StartColor);
        PropertyFloat(grid, lang.Word("gravity_modifier"), main.m_GravityModifier, 0.01f, -VALUE_LIMIT, VALUE_LIMIT);
        PropertyEnum(grid, lang.Word("simulation_space"), main.m_SimulationSpace,
                     TranslatedNames(A_SIMULATION_SPACE_KEYS).data(), IM_ARRAYSIZE(A_SIMULATION_SPACE_KEYS));
        PropertyFloat(grid, lang.Word("simulation_speed"), main.m_SimulationSpeed, 0.01f, 0.0f, MAX_SIMULATION_SPEED);
        PropertyCheckbox(grid, lang.Word("play_on_awake"), main.m_PlayOnAwake);
        PropertyInt(grid, lang.Word("max_particles"), main.m_MaxParticles, 0, MAX_PARTICLE_LIMIT);
        PropertyCheckbox(grid, lang.Word("auto_random_seed"), main.m_AutoRandomSeed);
        if (!main.m_AutoRandomSeed)
        {
            PropertyInt(grid, lang.Word("random_seed"), main.m_RandomSeed, 0, 1000000000);
        }
        EndParticleModule();
    }

    void DrawParticleBursts(SPropertyGrid& grid, std::vector<quark::SParticleBurst>& vBursts)
    {
        using namespace quark::particles;
        int removed = -1;
        for (size_t i = 0; i < vBursts.size(); ++i)
        {
            quark::SParticleBurst& burst = vBursts[i];
            ImGui::PushID(static_cast<int>(i));
            PropertyLabel(TextFormat(lang.Word("burst_n"), static_cast<int>(i + 1)), 0);
            if (ImGui::Button(lang.Word("remove")))
            {
                removed = static_cast<int>(i);
            }
            PropertyFloat(grid, lang.Word("time"), burst.m_Time, 0.01f, 0.0f, MAX_DURATION, 1);
            PropertyInt(grid, lang.Word("count"), burst.m_Count, 0, MAX_PARTICLE_LIMIT, 1);
            PropertyInt(grid, lang.Word("cycles"), burst.m_Cycles, 1, MAX_BURST_CYCLES, 1);
            PropertyFloat(grid, lang.Word("interval"), burst.m_Interval, 0.01f, MIN_BURST_INTERVAL, MAX_DURATION, 1);
            PropertySlider(grid, lang.Word("probability"), burst.m_Probability, 0.0f, 1.0f, 1);
            ImGui::PopID();
        }
        if (removed >= 0)
        {
            grid.m_pEditor->SaveState();
            vBursts.erase(vBursts.begin() + removed);
            grid.m_Changed = true;
        }
        PropertyLabel(lang.Word("bursts"), 0);
        ImGui::BeginDisabled(vBursts.size() >= static_cast<size_t>(MAX_BURST_COUNT));
        if (ImGui::Button(lang.Word("add_burst"), ImVec2(-FLT_MIN, 0.0f)))
        {
            grid.m_pEditor->SaveState();
            vBursts.emplace_back();
            grid.m_Changed = true;
        }
        ImGui::EndDisabled();
    }

    void DrawParticleShape(SPropertyGrid& grid, quark::SParticleShapeModule& shape)
    {
        using quark::EParticleShape;
        using quark::particles::VALUE_LIMIT;
        if (!BeginParticleModule(grid, lang.Word("shape"), &shape.m_Enabled))
        {
            return;
        }
        const char* const apShapes[] = { lang.Word("sphere"), lang.Word("hemisphere_2"), lang.Word("cone"),
                                         lang.Word("box"),    lang.Word("circle"),       lang.Word("edge") };
        PropertyEnum(grid, lang.Word("shape"), shape.m_Shape, apShapes, IM_ARRAYSIZE(apShapes));
        const bool isBox = shape.m_Shape == EParticleShape::BOX;
        const bool isEdge = shape.m_Shape == EParticleShape::EDGE;
        if (shape.m_Shape == EParticleShape::CONE)
        {
            PropertySlider(grid, lang.Word("angle"), shape.m_Angle, 0.0f, 90.0f);
        }
        if (!isBox)
        {
            PropertyFloat(grid, lang.Word("radius"), shape.m_Radius, 0.01f, 0.0f, VALUE_LIMIT);
        }
        if (!isBox && !isEdge)
        {
            PropertySlider(grid, lang.Word("radius_thickness"), shape.m_RadiusThickness, 0.0f, 1.0f);
        }
        if (shape.m_Shape == EParticleShape::CONE || shape.m_Shape == EParticleShape::CIRCLE)
        {
            PropertySlider(grid, lang.Word("arc"), shape.m_Arc, 0.0f, 360.0f);
        }
        PropertyVec3(grid, lang.Word("position"), shape.m_Position, 0.01f);
        PropertyVec3(grid, lang.Word("rotation"), shape.m_Rotation, 1.0f);
        PropertyVec3(grid, lang.Word("scale"), shape.m_Scale, 0.01f);
        PropertySlider(grid, lang.Word("randomize_direction"), shape.m_RandomizeDirection, 0.0f, 1.0f);
        EndParticleModule();
    }

    void DrawParticleLifetimeModules(SPropertyGrid& grid, quark::SParticleSettings& settings)
    {
        using namespace quark::particles;
        if (BeginParticleModule(grid, lang.Word("velocity_over_lifetime"), &settings.m_Velocity.m_Enabled))
        {
            PropertyVec3(grid, lang.Word("linear"), settings.m_Velocity.m_Linear, 0.01f);
            PropertyEnum(grid, lang.Word("space"), settings.m_Velocity.m_Space,
                         TranslatedNames(A_SIMULATION_SPACE_KEYS).data(), IM_ARRAYSIZE(A_SIMULATION_SPACE_KEYS));
            PropertyFloat(grid, lang.Word("drag"), settings.m_Velocity.m_Drag, 0.01f, 0.0f, VALUE_LIMIT);
            EndParticleModule();
        }
        const auto apply = [&grid](const SCurveWidgetResult& result, const auto& vNewKeys, auto& vKeys)
        {
            if (result.m_Started)
            {
                grid.m_pEditor->SaveState();
            }
            if (result.m_Changed)
            {
                vKeys = vNewKeys;
                grid.m_Changed = true;
            }
        };
        if (BeginParticleModule(grid, lang.Word("color_over_lifetime"), &settings.m_ColorOverLifetime.m_Enabled))
        {
            PropertyLabel(lang.Word("color"), 0);
            std::vector<quark::SParticleColorKey>& vKeys = settings.m_ColorOverLifetime.m_vKeys;
            const SCurveWidgetResult result = CCurveWidgets::EditGradient("Gradient", vKeys);
            apply(result, result.m_vColorKeys, vKeys);
            EndParticleModule();
        }
        if (BeginParticleModule(grid, lang.Word("size_over_lifetime"), &settings.m_SizeOverLifetime.m_Enabled))
        {
            PropertyLabel(lang.Word("size"), 0);
            std::vector<quark::SParticleCurveKey>& vKeys = settings.m_SizeOverLifetime.m_vKeys;
            const SCurveWidgetResult result = CCurveWidgets::EditCurve("Curve", vKeys);
            apply(result, result.m_vCurveKeys, vKeys);
            EndParticleModule();
        }
        if (BeginParticleModule(grid, lang.Word("rotation_over_lifetime"), &settings.m_RotationOverLifetime.m_Enabled))
        {
            PropertyParticleRange(grid, lang.Word("angular_velocity"),
                                  settings.m_RotationOverLifetime.m_AngularVelocity, 1.0f, -VALUE_LIMIT, VALUE_LIMIT);
            EndParticleModule();
        }
        if (BeginParticleModule(grid, lang.Word("texture_sheet_animation"), &settings.m_TextureSheet.m_Enabled))
        {
            PropertyInt(grid, lang.Word("tiles_x"), settings.m_TextureSheet.m_TilesX, 1, MAX_SHEET_TILES);
            PropertyInt(grid, lang.Word("tiles_y"), settings.m_TextureSheet.m_TilesY, 1, MAX_SHEET_TILES);
            PropertyFloat(grid, lang.Word("cycles"), settings.m_TextureSheet.m_Cycles, 0.05f, 0.0f, MAX_RATE);
            PropertyCheckbox(grid, lang.Word("random_start_frame"), settings.m_TextureSheet.m_RandomStartFrame);
            EndParticleModule();
        }
    }

    void DrawParticleRenderer(SPropertyGrid& grid, quark::SParticleRendererModule& renderer)
    {
        using quark::particles::VALUE_LIMIT;
        if (!BeginParticleModule(grid, lang.Word("renderer"), &renderer.m_Enabled))
        {
            return;
        }
        const char* const apRenderModes[] = { lang.Word("billboard"), lang.Word("stretched_billboard"),
                                              lang.Word("horizontal_billboard"), lang.Word("vertical_billboard") };
        const char* const apBlendModes[] = { lang.Word("alpha"), lang.Word("additive") };
        const char* const apSortModes[] = { lang.Word("none"), lang.Word("by_distance"), lang.Word("oldest_in_front"),
                                            lang.Word("youngest_in_front") };
        PropertyEnum(grid, lang.Word("render_mode"), renderer.m_RenderMode, apRenderModes, IM_ARRAYSIZE(apRenderModes));
        if (renderer.m_RenderMode == quark::EParticleRenderMode::STRETCHED_BILLBOARD)
        {
            PropertyFloat(grid, lang.Word("speed_scale"), renderer.m_SpeedScale, 0.01f, 0.0f, VALUE_LIMIT);
            PropertyFloat(grid, lang.Word("length_scale"), renderer.m_LengthScale, 0.01f, 0.0f, VALUE_LIMIT);
        }
        PropertyTexture(grid, lang.Word("texture"), renderer.m_Texture, lang.Word("default_particle"));
        PropertyEnum(grid, lang.Word("blending"), renderer.m_BlendMode, apBlendModes, IM_ARRAYSIZE(apBlendModes));
        PropertyEnum(grid, lang.Word("sort_mode"), renderer.m_SortMode, apSortModes, IM_ARRAYSIZE(apSortModes));
        PropertySortingLayer(grid, renderer.m_SortingLayerId, renderer.m_OrderInLayer);
        EndParticleModule();
    }
} // anonymous

void CComponentUIHelper::DrawParticleSystemComponent(CEditor& editor, CEntity& entity,
                                                     CParticleSystemComponent* pParticles)
{
    if (!pParticles)
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    quark::SParticleSettings& settings = pParticles->m_Settings;
    DrawParticleMain(grid, settings.m_Main);
    if (BeginParticleModule(grid, lang.Word("emission"), &settings.m_Emission.m_Enabled))
    {
        PropertyFloat(grid, lang.Word("rate_over_time"), settings.m_Emission.m_RateOverTime, 0.1f, 0.0f,
                      quark::particles::MAX_RATE);
        PropertyFloat(grid, lang.Word("rate_over_distance"), settings.m_Emission.m_RateOverDistance, 0.1f, 0.0f,
                      quark::particles::MAX_RATE);
        DrawParticleBursts(grid, settings.m_Emission.m_vBursts);
        EndParticleModule();
    }
    DrawParticleShape(grid, settings.m_Shape);
    DrawParticleLifetimeModules(grid, settings);
    DrawParticleRenderer(grid, settings.m_Renderer);
    if (grid.m_Changed)
    {
        quark::particles::Sanitize(settings);
        editor.m_SceneDirty = true;
    }
}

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

void CComponentUIHelper::DrawTilemapComponent(CEditor& editor, CEntity& entity, CTilemapComponent* pTilemap)
{
    if (!pTilemap || !BeginPropertyGrid("##TilemapProperties"))
    {
        return;
    }
    SPropertyGrid grid{ &editor, &entity };
    for (size_t i = 0; i < pTilemap->m_vTilesets.size(); ++i)
    {
        const std::string label = TextFormat(lang.Word("tileset_n"), static_cast<int>(i + 1));
        PropertyTexture(grid, label.c_str(), pTilemap->m_vTilesets[i], lang.Word("none_sprite"),
                        quark::CSpriteSystem::BUILTIN_SPRITES);
    }
    if (PropertyVec2(grid, lang.Word("cell_size"), pTilemap->m_CellSize, 0.01f))
    {
        pTilemap->m_CellSize = quark::tilemaps::ClampCellSize(pTilemap->m_CellSize);
    }
    PropertyColor(grid, lang.Word("color"), pTilemap->m_Color);
    PropertySpacer();
    PropertySortingLayer(grid, pTilemap->m_SortingLayerId, pTilemap->m_OrderInLayer);
    ImGui::EndTable();
    STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
    const int tilesetCount = static_cast<int>(pTilemap->m_vTilesets.size());
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    const float halfWidth = std::floor((ImGui::GetContentRegionAvail().x - spacing) * 0.5f);
    if (ImGui::Button(lang.Word("add_tileset"), ImVec2(halfWidth, 0.0f)))
    {
        editor.SaveState();
        pTilemap->m_vTilesets.emplace_back();
        state.m_PaletteSource = tilesetCount;
        grid.m_Changed = true;
    }
    ImGui::SameLine(0.0f, spacing);
    ImGui::BeginDisabled(state.m_PaletteSource >= tilesetCount);
    if (ImGui::Button(lang.Word("remove_tileset"), ImVec2(halfWidth, 0.0f)))
    {
        editor.SaveState();
        const int removed = state.m_PaletteSource;
        pTilemap->RemoveTileset(removed);
        if (!state.m_Brush.IsRuleTile() && state.m_Brush.m_Sprite.m_Tileset >= removed)
        {
            state.m_Brush.m_Sprite = {};
        }
        grid.m_Changed = true;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", lang.Word("removes_the_tileset_shown_in_the_palette"));
    DrawTilePalette(editor, entity, *pTilemap, grid);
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
    SAnimatorEditState& state = editor.m_Ui.m_AnimatorEdit;
    if (state.m_EntityId != entity.m_Id)
    {
        state.m_EntityId = entity.m_Id;
        state.m_SelectedClip = pAnimator->m_Controller.m_DefaultClip;
    }
    quark::SAnimatorController controller = pAnimator->m_Controller;
    float speed = pAnimator->m_Speed;
    const CSpriteRendererComponent* pRenderer = entity.Get<CSpriteRendererComponent>();
    SPropertyGrid grid{ &editor, &entity };
    if (BeginPropertyGrid("##AnimatorProperties"))
    {
        PropertyFloat(grid, lang.Word("speed"), speed, 0.01f, 0.0f, 100.0f);
        PropertyLabel(lang.Word("default_clip"), 0);
        AnimatorClipCombo("##DefaultClip", controller, controller.m_DefaultClip, false);
        ImGui::EndTable();
    }
    if (!pRenderer)
    {
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1.0f), "%s",
                           lang.Word("add_a_sprite_renderer_the_animator_draws"));
    }
    const int clipCount = static_cast<int>(controller.m_vClips.size());
    state.m_SelectedClip = clipCount > 0 ? std::clamp(state.m_SelectedClip, 0, clipCount - 1) : 0;
    const int entityIndex = static_cast<int>(&entity - editor.m_Scene.m_vEntities.data());
    CAnimatorPreview& preview = editor.m_Ui.m_AnimatorPreview;
    const bool previewing = pAnimator->m_Previewing;
    ImGui::BeginDisabled(clipCount == 0 || !pRenderer);
    if (ImGui::Button(previewing ? lang.Word("stop_preview") : lang.Word("preview"),
                      ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
    {
        if (previewing)
        {
            preview.Stop(editor);
        }
        else
        {
            preview.Start(editor, entityIndex, state.m_SelectedClip);
        }
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", lang.Word("plays_the_selected_clip_in_the_scene_vie"));
    if (const quark::SAnimationClip* pClip =
            quark::animator::GetCurrentClip(pAnimator->m_Controller, pAnimator->m_Runtime);
        previewing && pClip)
    {
        ImGui::TextDisabled(lang.Word("playing_n_sprite_n"), pClip->m_Name.c_str(),
                            quark::animator::GetFrame(*pClip, pAnimator->m_Runtime.m_Time));
    }

    ImGui::SeparatorText(lang.Word("clips"));
    for (int i = 0; i < clipCount; ++i)
    {
        ImGui::PushID(i);
        const quark::SAnimationClip& clip = controller.m_vClips[static_cast<size_t>(i)];
        const std::string label = i == controller.m_DefaultClip ? clip.m_Name + "  (default)" : clip.m_Name;
        if (ImGui::Selectable(label.c_str(), i == state.m_SelectedClip))
        {
            state.m_SelectedClip = i;
            if (previewing)
            {
                preview.Start(editor, entityIndex, i);
            }
        }
        ImGui::PopID();
    }
    const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
    const float halfWidth = std::floor((ImGui::GetContentRegionAvail().x - spacing) * 0.5f);
    ImGui::BeginDisabled(clipCount >= quark::animator::MAX_CLIPS);
    if (ImGui::Button(lang.Word("add_clip"), ImVec2(halfWidth, 0.0f)))
    {
        quark::SAnimationClip clip;
        clip.m_Name = UniqueAnimatorName("Clip", clipCount,
                                         [&controller](const std::string& candidate)
                                         {
                                             return quark::animator::FindClip(controller, candidate) >= 0;
                                         });
        clip.m_vFrames = { pRenderer ? pRenderer->m_SpriteIndex : 0 };
        controller.m_vClips.push_back(std::move(clip));
        state.m_SelectedClip = clipCount;
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, spacing);
    ImGui::BeginDisabled(clipCount == 0);
    if (ImGui::Button(lang.Word("remove_clip"), ImVec2(halfWidth, 0.0f)))
    {
        quark::animator::RemoveClip(controller, state.m_SelectedClip);
        state.m_SelectedClip = std::max(0, state.m_SelectedClip - 1);
    }
    ImGui::EndDisabled();
    if (state.m_SelectedClip < static_cast<int>(controller.m_vClips.size()))
    {
        quark::SAnimationClip& clip = controller.m_vClips[static_cast<size_t>(state.m_SelectedClip)];
        ImGui::SeparatorText(lang.Word("clip"));
        ImGui::PushID(state.m_SelectedClip);
        if (BeginPropertyGrid("##ClipProperties"))
        {
            PropertyLabel(lang.Word("name"), 0);
            AnimatorInputText("##ClipName", clip.m_Name);
            PropertyTexture(grid, lang.Word("sprite"), clip.m_Sprite, lang.Word("sprite_renderer_s"));
            PropertyFloat(grid, lang.Word("frames_per_second"), clip.m_FramesPerSecond, 0.1f, quark::animator::MIN_FPS,
                          quark::animator::MAX_FPS);
            PropertyCheckbox(grid, lang.Word("loop"), clip.m_Loop);
            ImGui::EndTable();
        }
        const std::string& sheet = clip.m_Sprite.empty() && pRenderer ? pRenderer->m_Sprite : clip.m_Sprite;
        DrawAnimationClipFrames(sheet, clip);
        ImGui::PopID();
    }

    ImGui::SeparatorText(lang.Word("parameters"));
    DrawAnimatorParameters(controller);

    ImGui::SeparatorText(lang.Word("transitions"));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("%s", lang.Word("checked_from_the_top_every_frame_any_sta"));
    ImGui::PopTextWrapPos();
    DrawAnimatorTransitions(controller, state.m_SelectedClip);

    const bool changed = controller != pAnimator->m_Controller || speed != pAnimator->m_Speed;
    if (changed)
    {
        if (!state.m_EditActive)
        {
            editor.SaveState();
        }
        pAnimator->m_Controller = quark::animator::Clamp(controller);
        pAnimator->m_Speed = speed;
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
    }
    state.m_EditActive = (changed || state.m_EditActive) && ImGui::IsAnyItemActive();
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

void CComponentUIHelper::DrawAddComponentPopup(CEditor& editor, CEntity& entity)
{
    CComponentManager* pComponents = entity.GetComponents();
    if (!pComponents)
    {
        return;
    }
    SInspectorUiState& state = editor.m_Ui.m_Inspector;
    if (ImGui::IsWindowAppearing())
    {
        state.m_aComponentSearch[0] = '\0';
        state.m_ComponentSearchSelection = 0;
        quark::script::CScriptEngine::Get().RefreshAvailableScripts(editor.m_ProjectPath);
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNavCursorVisible(false);
    ImGui::SetNextItemWidth(260.0f);
    if (ImGui::InputTextWithHint("##ComponentSearch", lang.Word("search_hint"), state.m_aComponentSearch,
                                 sizeof(state.m_aComponentSearch)))
    {
        state.m_ComponentSearchSelection = 0;
    }
    ImGui::Separator();

    const std::vector<SAddComponentEntry> vEntries = BuildAddComponentEntries(editor, *pComponents);
    const std::string query = ToLowerAscii(state.m_aComponentSearch);
    if (query.empty())
    {
        std::vector<std::string> vCategories;
        for (const SAddComponentEntry& entry : vEntries)
        {
            if (entry.m_Category.empty())
            {
                if (DrawAddComponentItem(entry, false))
                {
                    AddComponentFromEntry(editor, entity, entry);
                    ImGui::CloseCurrentPopup();
                }
            }
            else
            {
                const std::string root = entry.m_Category.substr(0, entry.m_Category.find('/'));
                if (std::find(vCategories.begin(), vCategories.end(), root) == vCategories.end())
                {
                    vCategories.push_back(root);
                }
            }
        }
        for (const std::string& category : vCategories)
        {
            if (!ImGui::BeginMenu(category.c_str()))
            {
                continue;
            }
            std::vector<std::string> vSubMenus;
            for (const SAddComponentEntry& entry : vEntries)
            {
                if (entry.m_Category == category)
                {
                    if (DrawAddComponentItem(entry, false))
                    {
                        AddComponentFromEntry(editor, entity, entry);
                        ImGui::CloseCurrentPopup();
                    }
                }
                else if (entry.m_Category.rfind(category + "/", 0) == 0)
                {
                    const std::string subMenu = entry.m_Category.substr(category.size() + 1);
                    if (std::find(vSubMenus.begin(), vSubMenus.end(), subMenu) == vSubMenus.end())
                    {
                        vSubMenus.push_back(subMenu);
                    }
                }
            }
            for (const std::string& subMenu : vSubMenus)
            {
                if (!ImGui::BeginMenu(subMenu.c_str()))
                {
                    continue;
                }
                for (const SAddComponentEntry& entry : vEntries)
                {
                    if (entry.m_Category == category + "/" + subMenu && DrawAddComponentItem(entry, false))
                    {
                        AddComponentFromEntry(editor, entity, entry);
                        ImGui::CloseCurrentPopup();
                    }
                }
                ImGui::EndMenu();
            }
            if (category == lang.Word("scripts") && quark::script::CScriptEngine::Get().GetAvailableScripts().empty())
            {
                ImGui::TextDisabled("%s", lang.Word("no_scripts"));
            }
            ImGui::EndMenu();
        }
        return;
    }

    std::vector<const SAddComponentEntry*> vMatches;
    std::vector<const SAddComponentEntry*> vContains;
    for (const SAddComponentEntry& entry : vEntries)
    {
        const std::string label = ToLowerAscii(entry.m_Label);
        const size_t found = label.find(query);
        if (found == 0)
        {
            vMatches.push_back(&entry);
        }
        else if (found != std::string::npos)
        {
            vContains.push_back(&entry);
        }
    }
    vMatches.insert(vMatches.end(), vContains.begin(), vContains.end());
    std::stable_partition(vMatches.begin(), vMatches.end(),
                          [](const SAddComponentEntry* pEntry)
                          {
                              return pEntry->m_Available;
                          });
    if (vMatches.empty())
    {
        ImGui::TextDisabled("%s", lang.Word("no_results"));
        return;
    }
    const int lastIndex = static_cast<int>(vMatches.size()) - 1;
    bool selectionMoved = false;
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
    {
        ++state.m_ComponentSearchSelection;
        selectionMoved = true;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
    {
        --state.m_ComponentSearchSelection;
        selectionMoved = true;
    }
    state.m_ComponentSearchSelection = std::clamp(state.m_ComponentSearchSelection, 0, lastIndex);
    if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))
    {
        AddComponentFromEntry(editor, entity, *vMatches[static_cast<size_t>(state.m_ComponentSearchSelection)]);
        ImGui::CloseCurrentPopup();
        return;
    }
    const float resultsHeight =
        std::min(320.0f, ImGui::GetFrameHeightWithSpacing() * static_cast<float>(vMatches.size()));
    ImGui::BeginChild("##ComponentResults", ImVec2(260.0f, resultsHeight));
    for (int i = 0; i <= lastIndex; ++i)
    {
        const SAddComponentEntry& entry = *vMatches[static_cast<size_t>(i)];
        ImGui::PushID(i);
        const bool selected = i == state.m_ComponentSearchSelection;
        if (DrawAddComponentItem(entry, selected))
        {
            AddComponentFromEntry(editor, entity, entry);
            ImGui::CloseCurrentPopup();
        }
        if (selected && selectionMoved)
        {
            ImGui::SetScrollHereY(0.5f);
        }
        if (!entry.m_Category.empty())
        {
            ImGui::SameLine(180.0f);
            ImGui::TextDisabled("%s", entry.m_Category.c_str());
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
}
