#include "tex.h"
#include "editor/editor_components_ui.h"
#include "scripting/script_component.h"
#include "scripting/script_engine.h"
#include "editor/editor_utils.h"
#include "editor/editor_scene_drop.h"
#include "editor/editor_viewers.h"
#include "editor/editor_desktop.h"
#include "imgui.h"
#include "text_mesh.h"
#include "models.h"
#include "entity.h"
#include "engine/physics_world.h"
#include "engine/transform.h"
#include "engine/scene_runtime.h"
#include "editor/editor.h"
#include "application_plugin_bridge.h"
#include "language_manager.h"
#include <algorithm>
#include <filesystem>
#include <cstdio>
#include <cstring>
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
            bool open = ImGui::CollapsingHeader(tabLabel.c_str(), ImGuiTreeNodeFlags_DefaultOpen);

            if (open)
            {
                ImGui::PushID("ComponentBody");
                ImGui::Spacing();

                bool isEnabled = pComp->m_Enabled;
                if (ImGui::Checkbox(lang.Word("enabled"), &isEnabled))
                {
                    editor.SaveState();
                    pComp->m_Enabled = isEnabled;
                    editor.m_SceneDirty = true;
                }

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
                    {
                        auto* pCamera = static_cast<CCameraComponent*>(pComp.get());
                        float fieldOfView = pCamera->m_FieldOfView;
                        const bool fieldOfViewChanged =
                            ImGui::SliderFloat("Field of View", &fieldOfView, 20.0f, 120.0f, "%.0f deg");
                        if (ImGui::IsItemActivated())
                        {
                            editor.SaveState();
                        }
                        if (fieldOfViewChanged)
                        {
                            pCamera->m_FieldOfView = fieldOfView;
                        }
                        break;
                    }
                    case COMPONENT_CUSTOM:
                        if (auto pText = std::dynamic_pointer_cast<CText3DComponent>(pComp))
                        {
                            Draw3dTextComponent(editor, entity, pText.get());
                        }
                        break;
                    case COMPONENT_TEXT:
                        DrawUiTextComponent(editor, static_cast<CTextComponent*>(pComp.get()));
                        break;
                    case COMPONENT_UI_RECT_TRANSFORM:
                        DrawUiRectTransformComponent(editor, static_cast<CUiRectTransformComponent*>(pComp.get()));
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
                        DrawSliderComponent(editor, static_cast<CSliderComponent*>(pComp.get()));
                        break;
                    case COMPONENT_TOGGLE:
                        DrawToggleComponent(editor, static_cast<CToggleComponent*>(pComp.get()));
                        break;
                    case COMPONENT_PROGRESS_BAR:
                        DrawProgressBarComponent(editor, static_cast<CProgressBarComponent*>(pComp.get()));
                        break;
                    case COMPONENT_SCROLL_VIEW:
                        DrawScrollViewComponent(editor, static_cast<CScrollViewComponent*>(pComp.get()));
                        break;
                    case COMPONENT_HORIZONTAL_LAYOUT:
                        DrawHorizontalLayoutComponent(editor, static_cast<CHorizontalLayoutComponent*>(pComp.get()));
                        break;
                    case COMPONENT_VERTICAL_LAYOUT:
                        DrawVerticalLayoutComponent(editor, static_cast<CVerticalLayoutComponent*>(pComp.get()));
                        break;
                    case COMPONENT_GRID_LAYOUT:
                        DrawGridLayoutComponent(editor, static_cast<CGridLayoutComponent*>(pComp.get()));
                        break;
                    case COMPONENT_CANVAS_GROUP:
                        DrawCanvasGroupComponent(editor, static_cast<CCanvasGroupComponent*>(pComp.get()));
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

                bool canRemove =
                    (pComp->GetType() != COMPONENT_TRANSFORM && pComp->GetType() != COMPONENT_UI_RECT_TRANSFORM &&
                     pComp->GetType() != COMPONENT_MESH);
                if (!canRemove)
                {
                    ImGui::BeginDisabled();
                }

                if (canRemove)
                {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.2f, 0.2f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
                    if (ImGui::Button(lang.Word("remove_component"), ImVec2(-1, 0)))
                    {
                        editor.m_Ui.m_Inspector.m_ComponentToRemove = static_cast<int>(i);
                    }
                    ImGui::PopStyleColor(2);
                }

                if (!canRemove)
                {
                    ImGui::EndDisabled();
                }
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

        if (ImGui::BeginPopup("AddComponentPopup"))
        {
            auto pComponentsManager = entity.GetComponents();

            const bool hasMaterial = [&]()
            {
                for (size_t j = 0; j < pComponentsManager->GetComponentCount(); ++j)
                {
                    auto pExisting = pComponentsManager->GetComponent(j);
                    if (pExisting && pExisting->GetType() == COMPONENT_MATERIAL)
                    {
                        return true;
                    }
                }
                return false;
            }();
            if (ImGui::MenuItem(lang.Word("material")))
            {
                if (!hasMaterial)
                {
                    editor.SaveState();
                    pComponentsManager->AddComponent(std::make_shared<CMaterialComponent>());
                }
            }

            const bool hasCollision = [&]()
            {
                for (size_t j = 0; j < pComponentsManager->GetComponentCount(); ++j)
                {
                    auto pExisting = pComponentsManager->GetComponent(j);
                    if (pExisting && pExisting->GetType() == COMPONENT_COLLISION)
                    {
                        return true;
                    }
                }
                return false;
            }();
            if (ImGui::MenuItem(lang.Word("collision")))
            {
                if (!hasCollision)
                {
                    editor.SaveState();
                    pComponentsManager->AddComponent(std::make_shared<CCollisionComponent>());
                }
            }

            const bool hasRigidbody = (pComponentsManager->GetRigidbody() != nullptr);
            if (ImGui::MenuItem("Rigidbody"))
            {
                if (!hasRigidbody)
                {
                    editor.SaveState();
                    pComponentsManager->AddComponent(std::make_shared<CRigidbodyComponent>());
                }
            }

            const bool hasLight = [&]()
            {
                for (size_t j = 0; j < pComponentsManager->GetComponentCount(); ++j)
                {
                    auto pExisting = pComponentsManager->GetComponent(j);
                    if (pExisting && pExisting->GetType() == COMPONENT_LIGHT)
                    {
                        return true;
                    }
                }
                return false;
            }();
            const bool hasCamera = [&]()
            {
                for (size_t j = 0; j < pComponentsManager->GetComponentCount(); ++j)
                {
                    auto pExisting = pComponentsManager->GetComponent(j);
                    if (pExisting && pExisting->GetType() == COMPONENT_CAMERA)
                    {
                        return true;
                    }
                }
                return false;
            }();
            if (ImGui::MenuItem("Camera"))
            {
                if (!hasCamera)
                {
                    editor.SaveState();
                    pComponentsManager->AddComponent(std::make_shared<CCameraComponent>());
                }
            }

            if (ImGui::MenuItem(lang.Word("light")))
            {
                if (!hasLight)
                {
                    editor.SaveState();
                    auto pLight = std::make_shared<CLightComponent>();
                    if (auto pTransform = entity.GetTransformComponent())
                    {
                        pLight->m_Light.m_Position = pTransform->m_Position;
                    }
                    pComponentsManager->AddComponent(pLight);
                }
            }

            const bool hasText = [&]()
            {
                for (size_t j = 0; j < pComponentsManager->GetComponentCount(); ++j)
                {
                    auto pExisting = pComponentsManager->GetComponent(j);
                    if (pExisting && pExisting->GetType() == COMPONENT_CUSTOM)
                    {
                        return true;
                    }
                }
                return false;
            }();
            const bool hasScript = [&]()
            {
                for (size_t j = 0; j < pComponentsManager->GetComponentCount(); ++j)
                {
                    auto pExisting = pComponentsManager->GetComponent(j);
                    if (pExisting && pExisting->GetType() == COMPONENT_SCRIPT)
                    {
                        return true;
                    }
                }
                return false;
            }();
            if (ImGui::MenuItem(lang.Word("script")))
            {
                if (!hasScript)
                {
                    editor.SaveState();
                    pComponentsManager->AddComponent(std::make_shared<CScriptComponent>());
                }
            }

            if (ImGui::MenuItem(lang.Word("text")))
            {
                if (!hasText)
                {
                    editor.SaveState();
                    pComponentsManager->AddComponent(std::make_shared<CText3DComponent>());
                }
            }

            const bool hasUi = [&]()
            {
                for (size_t j = 0; j < pComponentsManager->GetComponentCount(); ++j)
                {
                    auto pExisting = pComponentsManager->GetComponent(j);
                    if (pExisting && pExisting->GetType() == COMPONENT_UI)
                    {
                        return true;
                    }
                }
                return false;
            }();
            if (ImGui::MenuItem("Canvas"))
            {
                if (!pComponentsManager->GetComponentOfType<CCanvasComponent>())
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi(true);
                    pComponentsManager->AddComponent(std::make_shared<CCanvasComponent>());
                }
            }
            if (ImGui::MenuItem("Rect Transform"))
            {
                if (!pComponentsManager->GetComponentOfType<CUiRectTransformComponent>())
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi(false);
                    pComponentsManager->AddComponent(std::make_shared<CUiRectTransformComponent>());
                }
            }
            if (ImGui::MenuItem("Image"))
            {
                if (!pComponentsManager->GetComponentOfType<CImageComponent>())
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi(false);
                    if (!pComponentsManager->GetComponentOfType<CUiRectTransformComponent>())
                    {
                        pComponentsManager->AddComponent(std::make_shared<CUiRectTransformComponent>());
                    }
                    pComponentsManager->AddComponent(std::make_shared<CImageComponent>());
                }
            }
            if (ImGui::MenuItem("Panel"))
            {
                if (!pComponentsManager->GetComponentOfType<CPanelComponent>())
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi(false);
                    if (!pComponentsManager->GetComponentOfType<CUiRectTransformComponent>())
                    {
                        pComponentsManager->AddComponent(std::make_shared<CUiRectTransformComponent>());
                    }
                    pComponentsManager->AddComponent(std::make_shared<CPanelComponent>());
                }
            }
            if (ImGui::MenuItem("Button"))
            {
                if (!pComponentsManager->GetComponentOfType<CButtonComponent>())
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi(false);
                    if (!pComponentsManager->GetComponentOfType<CUiRectTransformComponent>())
                    {
                        pComponentsManager->AddComponent(std::make_shared<CUiRectTransformComponent>());
                    }
                    pComponentsManager->AddComponent(std::make_shared<CButtonComponent>());
                }
            }
            if (ImGui::MenuItem("Text"))
            {
                if (!pComponentsManager->GetComponentOfType<CTextComponent>())
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi(false);
                    if (!pComponentsManager->GetComponentOfType<CUiRectTransformComponent>())
                    {
                        pComponentsManager->AddComponent(std::make_shared<CUiRectTransformComponent>());
                    }
                    pComponentsManager->AddComponent(std::make_shared<CTextComponent>());
                }
            }
            if (ImGui::MenuItem("Slider"))
            {
                if (!pComponentsManager->GetComponentOfType<CSliderComponent>())
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi(false);
                    if (!pComponentsManager->GetComponentOfType<CUiRectTransformComponent>())
                    {
                        pComponentsManager->AddComponent(std::make_shared<CUiRectTransformComponent>());
                    }
                    pComponentsManager->AddComponent(std::make_shared<CSliderComponent>());
                }
            }
            if (ImGui::MenuItem("Toggle"))
            {
                if (!pComponentsManager->GetComponentOfType<CToggleComponent>())
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi(false);
                    if (!pComponentsManager->GetComponentOfType<CUiRectTransformComponent>())
                    {
                        pComponentsManager->AddComponent(std::make_shared<CUiRectTransformComponent>());
                    }
                    pComponentsManager->AddComponent(std::make_shared<CToggleComponent>());
                }
            }
            if (ImGui::MenuItem("Progress Bar"))
            {
                if (!pComponentsManager->GetComponentOfType<CProgressBarComponent>())
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi(false);
                    if (!pComponentsManager->GetComponentOfType<CUiRectTransformComponent>())
                    {
                        pComponentsManager->AddComponent(std::make_shared<CUiRectTransformComponent>());
                    }
                    pComponentsManager->AddComponent(std::make_shared<CProgressBarComponent>());
                }
            }
            if (ImGui::MenuItem("Scroll View"))
            {
                if (!pComponentsManager->GetComponentOfType<CScrollViewComponent>())
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi(false);
                    auto pRect = pComponentsManager->GetComponentOfType<CUiRectTransformComponent>();
                    if (!pRect)
                    {
                        pRect = std::make_shared<CUiRectTransformComponent>();
                        pComponentsManager->AddComponent(pRect);
                    }
                    pRect->m_ClipChildren = true;
                    pComponentsManager->AddComponent(std::make_shared<CScrollViewComponent>());
                }
            }
            if (ImGui::MenuItem("Horizontal Layout Group"))
            {
                if (!pComponentsManager->GetComponentOfType<CHorizontalLayoutComponent>())
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi(false);
                    if (!pComponentsManager->GetComponentOfType<CUiRectTransformComponent>())
                    {
                        pComponentsManager->AddComponent(std::make_shared<CUiRectTransformComponent>());
                    }
                    pComponentsManager->AddComponent(std::make_shared<CHorizontalLayoutComponent>());
                }
            }
            if (ImGui::MenuItem("Vertical Layout Group"))
            {
                if (!pComponentsManager->GetComponentOfType<CVerticalLayoutComponent>())
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi(false);
                    if (!pComponentsManager->GetComponentOfType<CUiRectTransformComponent>())
                    {
                        pComponentsManager->AddComponent(std::make_shared<CUiRectTransformComponent>());
                    }
                    pComponentsManager->AddComponent(std::make_shared<CVerticalLayoutComponent>());
                }
            }
            if (ImGui::MenuItem("Grid Layout Group"))
            {
                if (!pComponentsManager->GetComponentOfType<CGridLayoutComponent>())
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi(false);
                    if (!pComponentsManager->GetComponentOfType<CUiRectTransformComponent>())
                    {
                        pComponentsManager->AddComponent(std::make_shared<CUiRectTransformComponent>());
                    }
                    pComponentsManager->AddComponent(std::make_shared<CGridLayoutComponent>());
                }
            }
            if (ImGui::MenuItem("Canvas Group"))
            {
                if (!pComponentsManager->GetComponentOfType<CCanvasGroupComponent>())
                {
                    editor.SaveState();
                    if (!pComponentsManager->GetComponentOfType<CCanvasComponent>())
                    {
                        pComponentsManager->RemoveMeshAndMaterialForUi(false);
                        if (!pComponentsManager->GetComponentOfType<CUiRectTransformComponent>())
                        {
                            pComponentsManager->AddComponent(std::make_shared<CUiRectTransformComponent>());
                        }
                    }
                    pComponentsManager->AddComponent(std::make_shared<CCanvasGroupComponent>());
                }
            }
            if (ImGui::MenuItem("UI"))
            {
                if (!hasUi)
                {
                    editor.SaveState();
                    pComponentsManager->RemoveMeshAndMaterialForUi();
                    auto pUi = std::make_shared<CUiComponent>();
                    auto pRectTransform = std::make_shared<CUiRectTransformComponent>();
                    auto pText = std::make_shared<CTextComponent>();
                    pText->m_Text = "Button";
                    pComponentsManager->AddComponent(pRectTransform);
                    pComponentsManager->AddComponent(pUi);
                    pComponentsManager->AddComponent(pText);
                    pComponentsManager->RemoveMeshAndMaterialForUi();
                }
            }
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

    const char* apObjectTypeNames[] = {
        lang.Word("cube"),       lang.Word("sphere"), lang.Word("cone"), lang.Word("cylinder"),
        lang.Word("hemisphere"), lang.Word("torus"),  "Capsule"
    };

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

    ImGui::Text("Material slots: %d", pMesh->m_Model.materialCount);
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
        ImGui::Text("Slot %d: Albedo %s | Normal %s | Roughness %s | Metallic %s", slot, hasAlbedo ? "yes" : "no",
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
        ImGui::Text("Material assignment by slot");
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
            ImGui::Text("Slot %d", slot);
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

    ImGui::Text("Direct texture");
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
            pMat->m_Texture = editor.m_Assets.TextureByIndex(selectedTextureIndex).m_Texture;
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
    ImGui::Text("Normal map");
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
            const Texture2D normalTexture = editor.m_Assets.TextureByIndex(selectedNormalIndex).m_Texture;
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
                const Texture2D mapTexture = editor.m_Assets.TextureByIndex(selectedIndex).m_Texture;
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
        drawRowLabel("Material");
        ImGui::SetNextItemWidth(-FLT_MIN);
        const char* apMaterialPresets[] = { "None (Physic Material)", "Default", "Bouncy", "Ice", "Rubber", "Metal" };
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
        drawRowLabel("Type");
        ImGui::SetNextItemWidth(-FLT_MIN);
        const char* apColliderTypes[] = { "Box Collider", "Sphere Collider", "Capsule Collider", "Mesh Collider" };
        int colliderType = static_cast<int>(pCollision->m_ColliderType);
        if (ImGui::Combo("##ColType", &colliderType, apColliderTypes, IM_ARRAYSIZE(apColliderTypes)))
        {
            editor.SaveState();
            pCollision->m_ColliderType = static_cast<EColliderType>(colliderType);
            pCollision->m_Dirty = true;
            changed = true;
        }

        drawRowLabel("Visualize");
        if (ImGui::Checkbox("##ColVisualize", &pCollision->m_Visualize))
        {
            editor.SaveState();
            changed = true;
        }

        switch (pCollision->m_ColliderType)
        {
            case COLLIDER_BOX:
            {
                drawRowLabel("Is Trigger");
                if (ImGui::Checkbox("##ColIsTrigger", &pCollision->m_IsTrigger))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawRowLabel("Provides Contacts");
                if (ImGui::Checkbox("##ColProvidesContacts", &pCollision->m_ProvidesContacts))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawMaterialRow();

                drawRowLabel("Center");
                if (drawVec3Field("ColBoxCenter", pCollision->m_Center, 0.05f, -10000.0f, 10000.0f))
                {
                    pCollision->m_Dirty = true;
                    changed = true;
                }

                drawRowLabel("Size");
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
                drawRowLabel("Is Trigger");
                if (ImGui::Checkbox("##ColIsTrigger", &pCollision->m_IsTrigger))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawRowLabel("Provides Contacts");
                if (ImGui::Checkbox("##ColProvidesContacts", &pCollision->m_ProvidesContacts))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawMaterialRow();

                drawRowLabel("Center");
                if (drawVec3Field("ColSphereCenter", pCollision->m_Center, 0.05f, -10000.0f, 10000.0f))
                {
                    pCollision->m_Dirty = true;
                    changed = true;
                }

                drawRowLabel("Radius");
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
                drawRowLabel("Is Trigger");
                if (ImGui::Checkbox("##ColIsTrigger", &pCollision->m_IsTrigger))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawRowLabel("Provides Contacts");
                if (ImGui::Checkbox("##ColProvidesContacts", &pCollision->m_ProvidesContacts))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawMaterialRow();

                drawRowLabel("Center");
                if (drawVec3Field("ColCapCenter", pCollision->m_Center, 0.05f, -10000.0f, 10000.0f))
                {
                    pCollision->m_Dirty = true;
                    changed = true;
                }

                drawRowLabel("Radius");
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

                drawRowLabel("Height");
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

                drawRowLabel("Direction");
                ImGui::SetNextItemWidth(-FLT_MIN);
                const char* apDirections[] = { "X-Axis", "Y-Axis", "Z-Axis" };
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
                drawRowLabel("Convex");
                if (ImGui::Checkbox("##ColMeshConvex", &pCollision->m_Convex))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawRowLabel("Is Trigger");
                if (ImGui::Checkbox("##ColIsTrigger", &pCollision->m_IsTrigger))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawRowLabel("Provides Contacts");
                if (ImGui::Checkbox("##ColProvidesContacts", &pCollision->m_ProvidesContacts))
                {
                    editor.SaveState();
                    changed = true;
                }

                drawMaterialRow();

                drawRowLabel("Mesh");
                const CMeshComponent* pMeshComp = entity.GetMeshComponent();
                std::string meshLabel = "None (Mesh)";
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

    if (ImGui::InputText("Text", aBuf, sizeof(aBuf), ImGuiInputTextFlags_EnterReturnsTrue))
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

    drag("Size", pText->m_Size, 0.01f, 0.05f, 10.f);
    drag("Thickness", pText->m_Thickness, 0.01f, 0.01f, 5.f);
    drag("Letter Spacing", pText->m_LetterSpacing, 0.005f, 0.f, 100);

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

    ImGui::Text("Font");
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
        ImGui::TextDisabled("No fonts selected");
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
    vScriptNames.push_back("None (Script)");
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

        drawRowLabel("Script", true);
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
                        std::string currentLabel = "None (Entity)";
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
                            if (ImGui::Selectable("None (Entity)", field.m_EntityIdValue < 0))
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
                        if (editor.m_Ui.m_Layout.m_FileDragging &&
                            ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                            ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
                            !editor.m_Ui.m_AssetBrowser.m_Drag.m_FilePath.empty())
                        {
                            editor.SaveState();
                            field.m_AssetPathValue = editor.m_Ui.m_AssetBrowser.m_Drag.m_FilePath.generic_string();
                            valueChanged = true;
                        }
                        ImGui::SameLine(0.0f, 4.0f);
                        if (ImGui::Button("...##browse_asset_ref"))
                        {
                            const std::string browsed =
                                BrowseForFileDialog("Asset Files (*.prefab;*.png;*.jpg;*.wav;*.ogg;*.obj;*.glb)",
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
} // anonymous

void CComponentUIHelper::DrawUiRectTransformComponent(CEditor& editor, CUiRectTransformComponent* pRectTransform)
{
    if (!pRectTransform)
    {
        return;
    }

    bool changed = false;

    float aPos[2] = { pRectTransform->m_AnchoredPosition.x, pRectTransform->m_AnchoredPosition.y };
    if (ImGui::DragFloat2("Pos (X, Y)", aPos, 1.0f, -8192.0f, 8192.0f, "%.1f"))
    {
        pRectTransform->SetAnchoredPosition({ aPos[0], aPos[1] });
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    float aSize[2] = { pRectTransform->m_Size.x, pRectTransform->m_Size.y };
    if (ImGui::DragFloat2("Width / Height", aSize, 1.0f, 1.0f, 8192.0f, "%.1f"))
    {
        pRectTransform->m_Size = { std::max(1.0f, aSize[0]), std::max(1.0f, aSize[1]) };
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    if (ImGui::Button(lang.Word("anchor_presets")))
    {
        ImGui::OpenPopup("##AnchorPresetsPopup");
    }
    if (ImGui::BeginPopup("##AnchorPresetsPopup"))
    {
        ImGui::TextDisabled("%s", lang.Word("anchor_presets"));
        ImGui::Separator();

        struct SAnchorPreset
        {
            const char* m_pLabel;
            Vec2 m_Min;
            Vec2 m_Max;
            Vec2 m_Pivot;
            bool m_ResetOffsets;
        };
        static const SAnchorPreset aPresets[16] = { { "TL", { 0.0f, 0.0f }, { 0.0f, 0.0f }, { 0.0f, 0.0f }, false },
                                                    { "TC", { 0.5f, 0.0f }, { 0.5f, 0.0f }, { 0.5f, 0.0f }, false },
                                                    { "TR", { 1.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 0.0f }, false },
                                                    { "T-Str", { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.5f, 0.0f }, true },

                                                    { "ML", { 0.0f, 0.5f }, { 0.0f, 0.5f }, { 0.0f, 0.5f }, false },
                                                    { "MC", { 0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, 0.5f }, false },
                                                    { "MR", { 1.0f, 0.5f }, { 1.0f, 0.5f }, { 1.0f, 0.5f }, false },
                                                    { "M-Str", { 0.0f, 0.5f }, { 1.0f, 0.5f }, { 0.5f, 0.5f }, true },

                                                    { "BL", { 0.0f, 1.0f }, { 0.0f, 1.0f }, { 0.0f, 1.0f }, false },
                                                    { "BC", { 0.5f, 1.0f }, { 0.5f, 1.0f }, { 0.5f, 1.0f }, false },
                                                    { "BR", { 1.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, 1.0f }, false },
                                                    { "B-Str", { 0.0f, 1.0f }, { 1.0f, 1.0f }, { 0.5f, 1.0f }, true },

                                                    { "L-Str", { 0.0f, 0.0f }, { 0.0f, 1.0f }, { 0.0f, 0.5f }, true },
                                                    { "C-Str", { 0.5f, 0.0f }, { 0.5f, 1.0f }, { 0.5f, 0.5f }, true },
                                                    { "R-Str", { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 1.0f, 0.5f }, true },
                                                    { "Full", { 0.0f, 0.0f }, { 1.0f, 1.0f }, { 0.5f, 0.5f }, true } };

        for (int i = 0; i < 16; ++i)
        {
            if (i % 4 != 0)
            {
                ImGui::SameLine();
            }
            if (ImGui::Button(aPresets[i].m_pLabel, ImVec2(48.0f, 28.0f)))
            {
                editor.SaveState();
                pRectTransform->m_AnchorMin = aPresets[i].m_Min;
                pRectTransform->m_AnchorMax = aPresets[i].m_Max;
                pRectTransform->m_Pivot = aPresets[i].m_Pivot;
                pRectTransform->SetAnchoredPosition({ 0.0f, 0.0f });
                if (aPresets[i].m_ResetOffsets)
                {
                    pRectTransform->m_OffsetMin = { 0.0f, 0.0f };
                    pRectTransform->m_OffsetMax = { 0.0f, 0.0f };
                }
                changed = true;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndPopup();
    }

    float aAnchorMin[2] = { pRectTransform->m_AnchorMin.x, pRectTransform->m_AnchorMin.y };
    if (ImGui::DragFloat2("Anchor Min", aAnchorMin, 0.01f, 0.0f, 1.0f, "%.2f"))
    {
        pRectTransform->m_AnchorMin = { std::clamp(aAnchorMin[0], 0.0f, 1.0f), std::clamp(aAnchorMin[1], 0.0f, 1.0f) };
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    float aAnchorMax[2] = { pRectTransform->m_AnchorMax.x, pRectTransform->m_AnchorMax.y };
    if (ImGui::DragFloat2("Anchor Max", aAnchorMax, 0.01f, 0.0f, 1.0f, "%.2f"))
    {
        pRectTransform->m_AnchorMax = { std::clamp(aAnchorMax[0], 0.0f, 1.0f), std::clamp(aAnchorMax[1], 0.0f, 1.0f) };
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    float aPivot[2] = { pRectTransform->m_Pivot.x, pRectTransform->m_Pivot.y };
    if (ImGui::DragFloat2("Pivot", aPivot, 0.01f, 0.0f, 1.0f, "%.2f"))
    {
        pRectTransform->m_Pivot = { std::clamp(aPivot[0], 0.0f, 1.0f), std::clamp(aPivot[1], 0.0f, 1.0f) };
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    float rotation = pRectTransform->m_Rotation2D;
    if (ImGui::DragFloat("Rotation", &rotation, 0.5f, -360.0f, 360.0f, "%.1f deg"))
    {
        pRectTransform->m_Rotation2D = rotation;
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    float aScale[2] = { pRectTransform->m_Scale2D.x, pRectTransform->m_Scale2D.y };
    if (ImGui::DragFloat2("Scale", aScale, 0.01f, -100.0f, 100.0f, "%.2f"))
    {
        pRectTransform->m_Scale2D = { aScale[0], aScale[1] };
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    bool clipChildren = pRectTransform->m_ClipChildren;
    if (ImGui::Checkbox("Clip Children", &clipChildren))
    {
        editor.SaveState();
        pRectTransform->m_ClipChildren = clipChildren;
        changed = true;
    }

    if (changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawCanvasComponent(CEditor& editor, CEntity& entity, CCanvasComponent* pCanvas)
{
    if (!pCanvas)
    {
        return;
    }

    bool changed = false;

    const char* apRenderModes[] = { "Screen Space - Overlay", "Screen Space - Camera", "World Space" };
    int currentMode = static_cast<int>(pCanvas->m_RenderMode);
    if (ImGui::Combo("Render Mode", &currentMode, apRenderModes, IM_ARRAYSIZE(apRenderModes)))
    {
        editor.SaveState();
        pCanvas->m_RenderMode = static_cast<ECanvasRenderMode>(currentMode);
        changed = true;
    }

    auto drawCameraCombo = [&](const char* label, int& cameraId)
    {
        std::string preview = "None (-1)";
        if (cameraId >= 0)
        {
            for (int eIdx = 0; eIdx < static_cast<int>(editor.m_Scene.m_vEntities.size()); ++eIdx)
            {
                const auto& ent = editor.m_Scene.m_vEntities[eIdx];
                if (ent.m_Id == cameraId || eIdx == cameraId)
                {
                    preview = ent.m_Name + " (" + std::to_string(ent.m_Id) + ")";
                    break;
                }
            }
        }

        if (ImGui::BeginCombo(label, preview.c_str()))
        {
            const bool selectedNone = (cameraId == -1);
            if (ImGui::Selectable("None (-1)", selectedNone))
            {
                editor.SaveState();
                cameraId = -1;
                changed = true;
            }
            for (int eIdx = 0; eIdx < static_cast<int>(editor.m_Scene.m_vEntities.size()); ++eIdx)
            {
                const auto& ent = editor.m_Scene.m_vEntities[eIdx];
                if (ent.GetCameraComponent())
                {
                    const bool isSelected = (cameraId == ent.m_Id || cameraId == eIdx);
                    const std::string name = ent.m_Name + " (" + std::to_string(ent.m_Id) + ")";
                    if (ImGui::Selectable(name.c_str(), isSelected))
                    {
                        editor.SaveState();
                        cameraId = ent.m_Id;
                        changed = true;
                    }
                }
            }
            ImGui::EndCombo();
        }
    };

    if (pCanvas->m_RenderMode == ECanvasRenderMode::WORLD_SPACE)
    {
        float aSize[2] = { pCanvas->m_Width, pCanvas->m_Height };
        if (ImGui::DragFloat2("Canvas Size", aSize, 1.0f, 10.0f, 8192.0f, "%.0f"))
        {
            pCanvas->m_Width = std::max(10.0f, aSize[0]);
            pCanvas->m_Height = std::max(10.0f, aSize[1]);
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        int eventCam = pCanvas->m_EventCameraEntityId;
        drawCameraCombo("Event Camera", eventCam);
        if (eventCam != pCanvas->m_EventCameraEntityId)
        {
            pCanvas->m_EventCameraEntityId = eventCam;
            changed = true;
        }

        bool overrideSorting = pCanvas->m_OverrideSorting;
        if (ImGui::Checkbox("Override Sorting", &overrideSorting))
        {
            editor.SaveState();
            pCanvas->m_OverrideSorting = overrideSorting;
            changed = true;
        }

        int sortOrder = pCanvas->m_SortingOrder;
        if (ImGui::InputInt("Sort Order", &sortOrder))
        {
            pCanvas->m_SortingOrder = sortOrder;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        float matchWidthOrHeight = pCanvas->m_MatchWidthOrHeight;
        if (ImGui::SliderFloat("Match Width Or Height", &matchWidthOrHeight, 0.0f, 1.0f, "%.2f"))
        {
            pCanvas->m_MatchWidthOrHeight = matchWidthOrHeight;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        bool pixelPerfect = pCanvas->m_PixelPerfect;
        if (ImGui::Checkbox("Pixel Perfect", &pixelPerfect))
        {
            editor.SaveState();
            pCanvas->m_PixelPerfect = pixelPerfect;
            changed = true;
        }
    }
    else if (pCanvas->m_RenderMode == ECanvasRenderMode::SCREEN_SPACE_CAMERA)
    {
        bool pixelPerfect = pCanvas->m_PixelPerfect;
        if (ImGui::Checkbox("Pixel Perfect", &pixelPerfect))
        {
            editor.SaveState();
            pCanvas->m_PixelPerfect = pixelPerfect;
            changed = true;
        }

        int renderCam = pCanvas->m_RenderCameraEntityId;
        drawCameraCombo("Render Camera", renderCam);
        if (renderCam != pCanvas->m_RenderCameraEntityId)
        {
            pCanvas->m_RenderCameraEntityId = renderCam;
            changed = true;
        }

        float planeDist = pCanvas->m_PlaneDistance;
        if (ImGui::DragFloat("Plane Distance", &planeDist, 1.0f, 0.1f, 10000.0f, "%.1f"))
        {
            pCanvas->m_PlaneDistance = planeDist;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        float scaleFactor = pCanvas->m_ScaleFactor;
        if (ImGui::DragFloat("Scale Factor", &scaleFactor, 0.05f, 0.1f, 10.0f, "%.2f"))
        {
            pCanvas->m_ScaleFactor = scaleFactor;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        float aRefRes[2] = { pCanvas->m_ReferenceResolution.x, pCanvas->m_ReferenceResolution.y };
        if (ImGui::DragFloat2("Reference Resolution", aRefRes, 1.0f, 100.0f, 8192.0f, "%.0f"))
        {
            pCanvas->m_ReferenceResolution = { aRefRes[0], aRefRes[1] };
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        float matchWidthOrHeight = pCanvas->m_MatchWidthOrHeight;
        if (ImGui::SliderFloat("Match Width Or Height", &matchWidthOrHeight, 0.0f, 1.0f, "%.2f"))
        {
            pCanvas->m_MatchWidthOrHeight = matchWidthOrHeight;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        int sortOrder = pCanvas->m_SortingOrder;
        if (ImGui::InputInt("Sort Order", &sortOrder))
        {
            pCanvas->m_SortingOrder = sortOrder;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
    }
    else
    {
        bool pixelPerfect = pCanvas->m_PixelPerfect;
        if (ImGui::Checkbox("Pixel Perfect", &pixelPerfect))
        {
            editor.SaveState();
            pCanvas->m_PixelPerfect = pixelPerfect;
            changed = true;
        }

        int sortOrder = pCanvas->m_SortingOrder;
        if (ImGui::InputInt("Sort Order", &sortOrder))
        {
            pCanvas->m_SortingOrder = sortOrder;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        int targetDisplay = pCanvas->m_TargetDisplay;
        if (ImGui::InputInt("Target Display", &targetDisplay))
        {
            pCanvas->m_TargetDisplay = targetDisplay;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        float scaleFactor = pCanvas->m_ScaleFactor;
        if (ImGui::DragFloat("Scale Factor", &scaleFactor, 0.05f, 0.1f, 10.0f, "%.2f"))
        {
            pCanvas->m_ScaleFactor = scaleFactor;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        float matchWidthOrHeight = pCanvas->m_MatchWidthOrHeight;
        if (ImGui::SliderFloat("Match Width Or Height", &matchWidthOrHeight, 0.0f, 1.0f, "%.2f"))
        {
            pCanvas->m_MatchWidthOrHeight = matchWidthOrHeight;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        float aRefRes[2] = { pCanvas->m_ReferenceResolution.x, pCanvas->m_ReferenceResolution.y };
        if (ImGui::DragFloat2("Reference Resolution", aRefRes, 1.0f, 100.0f, 8192.0f, "%.0f"))
        {
            pCanvas->m_ReferenceResolution = { aRefRes[0], aRefRes[1] };
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
    }

    if (changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawImageComponent(CEditor& editor, CEntity& entity, CImageComponent* pImage)
{
    if (!pImage)
    {
        return;
    }

    bool changed = false;

    char aTexturePath[512] = {};
    std::snprintf(aTexturePath, sizeof(aTexturePath), "%s", pImage->m_SourceTexture.c_str());
    if (ImGui::InputText("Source Image", aTexturePath, sizeof(aTexturePath)))
    {
        pImage->m_SourceTexture = aTexturePath;
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }
    ImGui::SameLine();
    if (ImGui::Button("...##BrowseImageTexture"))
    {
        const std::string browsed = BrowseForFileDialog(
            "Image Files (*.png;*.jpg;*.jpeg;*.bmp)",
            "Image Files (*.png;*.jpg;*.jpeg;*.bmp)\0*.png;*.jpg;*.jpeg;*.bmp\0All Files (*.*)\0*.*\0");
        if (!browsed.empty())
        {
            editor.SaveState();
            pImage->m_SourceTexture = browsed;
            changed = true;
        }
    }

    if (EditGuiColor4(editor, "Color##Img", pImage->m_Color))
    {
        changed = true;
    }

    char aMaterialPath[512] = {};
    std::snprintf(aMaterialPath, sizeof(aMaterialPath), "%s", pImage->m_Material.c_str());
    if (ImGui::InputText("Material", aMaterialPath, sizeof(aMaterialPath)))
    {
        pImage->m_Material = aMaterialPath;
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }
    ImGui::SameLine();
    if (ImGui::Button("...##BrowseImageMaterial"))
    {
        const std::string browsed =
            BrowseForFileDialog("Material Files (*.mtl)", "Material Files (*.mtl)\0*.mtl\0All Files (*.*)\0*.*\0");
        if (!browsed.empty())
        {
            editor.SaveState();
            pImage->m_Material = browsed;
            changed = true;
        }
    }

    bool raycastTarget = pImage->m_RaycastTarget;
    if (ImGui::Checkbox("Raycast Target", &raycastTarget))
    {
        editor.SaveState();
        pImage->m_RaycastTarget = raycastTarget;
        changed = true;
    }

    const char* apImageTypes[] = { "Simple", "Sliced", "Tiled", "Filled" };
    int currentType = static_cast<int>(pImage->m_ImageType);
    if (ImGui::Combo("Image Type", &currentType, apImageTypes, IM_ARRAYSIZE(apImageTypes)))
    {
        editor.SaveState();
        pImage->m_ImageType = static_cast<EUiImageType>(currentType);
        changed = true;
    }

    bool preserveAspect = pImage->m_PreserveAspect;
    if (ImGui::Checkbox("Preserve Aspect", &preserveAspect))
    {
        editor.SaveState();
        pImage->m_PreserveAspect = preserveAspect;
        changed = true;
    }

    if (pImage->m_ImageType == EUiImageType::SLICED)
    {
        bool fillCenter = pImage->m_FillCenter;
        if (ImGui::Checkbox("Fill Center", &fillCenter))
        {
            editor.SaveState();
            pImage->m_FillCenter = fillCenter;
            changed = true;
        }
        if (ImGui::DragFloat4("Slice Border", pImage->m_aBorder.data(), 1.0f, 0.0f, 4096.0f, "%.0f"))
        {
            for (float& border : pImage->m_aBorder)
            {
                border = std::max(0.0f, border);
            }
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
    }
    else if (pImage->m_ImageType == EUiImageType::FILLED)
    {
        float fillAmount = pImage->m_FillAmount;
        if (ImGui::SliderFloat("Fill Amount", &fillAmount, 0.0f, 1.0f, "%.2f"))
        {
            pImage->m_FillAmount = fillAmount;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
    }

    if (changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawPanelComponent(CEditor& editor, CEntity& entity, CPanelComponent* pPanel)
{
    if (!pPanel)
    {
        return;
    }

    bool changed = false;

    char aImagePath[512] = {};
    std::snprintf(aImagePath, sizeof(aImagePath), "%s", pPanel->m_BackgroundImage.c_str());
    if (ImGui::InputText("Background Image", aImagePath, sizeof(aImagePath)))
    {
        pPanel->m_BackgroundImage = aImagePath;
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }
    ImGui::SameLine();
    if (ImGui::Button("...##BrowsePanelImage"))
    {
        const std::string browsed = BrowseForFileDialog(
            "Image Files (*.png;*.jpg;*.jpeg;*.bmp)",
            "Image Files (*.png;*.jpg;*.jpeg;*.bmp)\0*.png;*.jpg;*.jpeg;*.bmp\0All Files (*.*)\0*.*\0");
        if (!browsed.empty())
        {
            editor.SaveState();
            pPanel->m_BackgroundImage = browsed;
            changed = true;
        }
    }

    if (EditGuiColor4(editor, "Background Color##Pnl", pPanel->m_BackgroundColor))
    {
        changed = true;
    }

    bool raycastTarget = pPanel->m_RaycastTarget;
    if (ImGui::Checkbox("Raycast Target", &raycastTarget))
    {
        editor.SaveState();
        pPanel->m_RaycastTarget = raycastTarget;
        changed = true;
    }

    if (changed)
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

    bool changed = false;

    bool interactable = pButton->m_Interactable;
    if (ImGui::Checkbox("Interactable", &interactable))
    {
        editor.SaveState();
        pButton->m_Interactable = interactable;
        changed = true;
    }

    const char* apTransitions[] = { "None", "Color Tint", "Sprite Swap", "Animation" };
    int currentTransition = static_cast<int>(pButton->m_Transition);
    if (ImGui::Combo("Transition", &currentTransition, apTransitions, IM_ARRAYSIZE(apTransitions)))
    {
        editor.SaveState();
        pButton->m_Transition = static_cast<EUiTransition>(currentTransition);
        changed = true;
    }

    if (pButton->m_Transition == EUiTransition::COLOR_TINT)
    {
        if (EditGuiColor4(editor, "Normal Color##Btn", pButton->m_NormalColor))
        {
            changed = true;
        }
        if (EditGuiColor4(editor, "Highlighted Color##Btn", pButton->m_HighlightedColor))
        {
            changed = true;
        }
        if (EditGuiColor4(editor, "Pressed Color##Btn", pButton->m_PressedColor))
        {
            changed = true;
        }
        if (EditGuiColor4(editor, "Selected Color##Btn", pButton->m_SelectedColor))
        {
            changed = true;
        }
        if (EditGuiColor4(editor, "Disabled Color##Btn", pButton->m_DisabledColor))
        {
            changed = true;
        }

        float colorMultiplier = pButton->m_ColorMultiplier;
        if (ImGui::SliderFloat("Color Multiplier", &colorMultiplier, 1.0f, 5.0f, "%.1f"))
        {
            pButton->m_ColorMultiplier = colorMultiplier;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        float fadeDuration = pButton->m_FadeDuration;
        if (ImGui::DragFloat("Fade Duration", &fadeDuration, 0.01f, 0.0f, 5.0f, "%.2f s"))
        {
            pButton->m_FadeDuration = fadeDuration;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
    }
    else if (pButton->m_Transition == EUiTransition::SPRITE_SWAP)
    {
        char aHighlighted[512] = {};
        std::snprintf(aHighlighted, sizeof(aHighlighted), "%s", pButton->m_SpriteSwapHighlighted.c_str());
        if (ImGui::InputText("Highlighted Sprite", aHighlighted, sizeof(aHighlighted)))
        {
            pButton->m_SpriteSwapHighlighted = aHighlighted;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }

        char aPressed[512] = {};
        std::snprintf(aPressed, sizeof(aPressed), "%s", pButton->m_SpriteSwapPressed.c_str());
        if (ImGui::InputText("Pressed Sprite", aPressed, sizeof(aPressed)))
        {
            pButton->m_SpriteSwapPressed = aPressed;
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
    }

    const char* apNavigations[] = { "None", "Horizontal", "Vertical", "Automatic", "Explicit" };
    int currentNav = static_cast<int>(pButton->m_Navigation);
    if (ImGui::Combo("Navigation", &currentNav, apNavigations, IM_ARRAYSIZE(apNavigations)))
    {
        editor.SaveState();
        pButton->m_Navigation = static_cast<EUiNavigation>(currentNav);
        changed = true;
    }
    if (pButton->m_Navigation == EUiNavigation::EXPLICIT)
    {
        static const char* apDirections[] = { "Up", "Right", "Down", "Left" };
        for (size_t direction = 0; direction < pButton->m_aNavigationTargetIds.size(); ++direction)
        {
            int targetId = pButton->m_aNavigationTargetIds[direction];
            if (ImGui::InputInt(apDirections[direction], &targetId))
            {
                editor.SaveState();
                pButton->m_aNavigationTargetIds[direction] = targetId;
                changed = true;
            }
        }
    }

    char aAction[512] = {};
    std::snprintf(aAction, sizeof(aAction), "%s", pButton->m_OnClickAction.c_str());
    if (ImGui::InputText("On Click Action", aAction, sizeof(aAction)))
    {
        pButton->m_OnClickAction = aAction;
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    static const char* apEventNames[] = { "Pointer Enter", "Pointer Exit", "Pointer Down", "Pointer Up",
                                          "Click",         "Begin Drag",   "Drag",         "End Drag",
                                          "Drop",          "Select",       "Deselect",     "Submit" };
    ImGui::TextUnformatted("Event Callbacks");
    ImGui::Separator();
    if (ImGui::Button("Add Event Callback"))
    {
        editor.SaveState();
        pButton->m_vEventCallbacks.push_back({});
        changed = true;
    }

    for (size_t callbackIndex = 0; callbackIndex < pButton->m_vEventCallbacks.size(); ++callbackIndex)
    {
        ImGui::PushID(static_cast<int>(callbackIndex));
        SUiEventCallback& callback = pButton->m_vEventCallbacks[callbackIndex];
        int event = static_cast<int>(callback.m_Event);
        if (ImGui::Combo("Event", &event, apEventNames, IM_ARRAYSIZE(apEventNames)))
        {
            editor.SaveState();
            callback.m_Event = static_cast<EUiEventType>(event);
            changed = true;
        }

        char aCallbackAction[512] = {};
        std::snprintf(aCallbackAction, sizeof(aCallbackAction), "%s", callback.m_Action.c_str());
        const bool actionChanged = ImGui::InputText("Action", aCallbackAction, sizeof(aCallbackAction));
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
        if (actionChanged)
        {
            callback.m_Action = aCallbackAction;
            changed = true;
        }

        if (ImGui::Button("Remove Callback"))
        {
            editor.SaveState();
            pButton->m_vEventCallbacks.erase(pButton->m_vEventCallbacks.begin() + callbackIndex);
            changed = true;
            ImGui::PopID();
            break;
        }
        ImGui::Separator();
        ImGui::PopID();
    }

    bool raycastTarget = pButton->m_RaycastTarget;
    if (ImGui::Checkbox("Raycast Target", &raycastTarget))
    {
        editor.SaveState();
        pButton->m_RaycastTarget = raycastTarget;
        changed = true;
    }

    if (changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawUiTextComponent(CEditor& editor, CTextComponent* pText)
{
    if (!pText)
    {
        return;
    }

    bool changed = false;
    char aText[4096] = {};
    std::snprintf(aText, sizeof(aText), "%s", pText->m_Text.c_str());
    const bool textChanged = ImGui::InputTextMultiline("##Text", aText, sizeof(aText), ImVec2(-1.0f, 82.0f));
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }
    if (textChanged)
    {
        pText->m_Text = aText;
        changed = true;
    }

    ImGui::Spacing();
    ImGui::TextUnformatted("Character");
    SFontPickerState& fonts = editor.m_Ui.m_FontPicker;
    auto rebuildFontNamePtrs = [&fonts]()
    {
        fonts.m_vFontNames.clear();
        fonts.m_vFontNames.reserve(fonts.m_vFonts.size());
        for (const auto& fontEntry : fonts.m_vFonts)
        {
            fonts.m_vFontNames.push_back(fontEntry.first.c_str());
        }
    };

    if (!fonts.m_Scanned)
    {
        fonts.m_vFonts = CFreetypeTextMesh::GetSystemFonts();
        rebuildFontNamePtrs();
        fonts.m_Scanned = true;
    }

    auto equalsIgnoreCase = [](const std::string& a, const std::string& b) -> bool
    {
        if (a.size() != b.size())
        {
            return false;
        }
        for (size_t i = 0; i < a.size(); ++i)
        {
            if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            {
                return false;
            }
        }
        return true;
    };

    if (!pText->m_Font.empty() && !equalsIgnoreCase(pText->m_Font, "Default (Rubik)"))
    {
        const std::string fontStem = std::filesystem::path(pText->m_Font).stem().string();
        bool foundInFonts = false;
        for (size_t i = 0; i < fonts.m_vFonts.size(); ++i)
        {
            if (fonts.m_vFonts[i].second == pText->m_Font || equalsIgnoreCase(fonts.m_vFonts[i].first, pText->m_Font) ||
                (!fontStem.empty() && equalsIgnoreCase(fonts.m_vFonts[i].first, fontStem)))
            {
                foundInFonts = true;
                break;
            }
        }
        if (!foundInFonts)
        {
            fonts.m_vFonts.emplace_back(fontStem.empty() ? pText->m_Font : fontStem, pText->m_Font);
            rebuildFontNamePtrs();
        }
    }

    std::vector<const char*> vUiFontNames;
    vUiFontNames.reserve(fonts.m_vFonts.size() + 1);
    vUiFontNames.push_back("Default (Rubik)");
    for (const auto& fontEntry : fonts.m_vFonts)
    {
        vUiFontNames.push_back(fontEntry.first.c_str());
    }

    int selectedFontIdx = 0;
    if (!pText->m_Font.empty() && !equalsIgnoreCase(pText->m_Font, "Default (Rubik)"))
    {
        const std::string fontStem = std::filesystem::path(pText->m_Font).stem().string();
        for (size_t i = 0; i < fonts.m_vFonts.size(); ++i)
        {
            if (fonts.m_vFonts[i].second == pText->m_Font || equalsIgnoreCase(fonts.m_vFonts[i].first, pText->m_Font) ||
                (!fontStem.empty() && equalsIgnoreCase(fonts.m_vFonts[i].first, fontStem)))
            {
                selectedFontIdx = static_cast<int>(i) + 1;
                break;
            }
        }
    }

    if (ImGui::Combo("Font", &selectedFontIdx, vUiFontNames.data(), static_cast<int>(vUiFontNames.size())))
    {
        editor.SaveState();
        if (selectedFontIdx <= 0 || selectedFontIdx > static_cast<int>(fonts.m_vFonts.size()))
        {
            pText->m_Font = "Default (Rubik)";
        }
        else
        {
            pText->m_Font = fonts.m_vFonts[static_cast<size_t>(selectedFontIdx - 1)].second;
        }
        changed = true;
    }
    if (!pText->m_Font.empty() && ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("%s", pText->m_Font.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("...##BrowseUiFont"))
    {
        const std::string browsedFont = BrowseForFileDialog(
            "Font Files (*.ttf;*.otf)", "Font Files (*.ttf;*.otf)\0*.ttf;*.otf\0All Files (*.*)\0*.*\0");
        if (!browsedFont.empty())
        {
            editor.SaveState();
            pText->m_Font = browsedFont;
            const std::string fontStem = std::filesystem::path(browsedFont).stem().string();
            bool existsInFonts = false;
            for (const auto& fontEntry : fonts.m_vFonts)
            {
                if (fontEntry.second == browsedFont)
                {
                    existsInFonts = true;
                    break;
                }
            }
            if (!existsInFonts)
            {
                fonts.m_vFonts.emplace_back(fontStem.empty() ? browsedFont : fontStem, browsedFont);
                rebuildFontNamePtrs();
            }
            changed = true;
        }
    }

    const char* apFontStyles[] = { "Normal", "Bold", "Italic", "Bold Italic" };
    int fontStyle = static_cast<int>(pText->m_FontStyle);
    if (ImGui::Combo("Font Style", &fontStyle, apFontStyles, IM_ARRAYSIZE(apFontStyles)))
    {
        editor.SaveState();
        pText->m_FontStyle = static_cast<EUiTextFontStyle>(fontStyle);
        changed = true;
    }

    float fontSize = pText->m_FontSize;
    const bool fontSizeChanged = ImGui::InputFloat("Font Size", &fontSize, 1.0f, 5.0f, "%.0f");
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }
    if (fontSizeChanged)
    {
        pText->m_FontSize = std::clamp(fontSize, 1.0f, 256.0f);
        changed = true;
    }

    float lineSpacing = pText->m_LineSpacing;
    const bool lineSpacingChanged = ImGui::InputFloat("Line Spacing", &lineSpacing, 0.1f, 1.0f, "%.2f");
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }
    if (lineSpacingChanged)
    {
        pText->m_LineSpacing = std::clamp(lineSpacing, 0.1f, 10.0f);
        changed = true;
    }

    bool richText = pText->m_RichText;
    if (ImGui::Checkbox("Rich Text", &richText))
    {
        editor.SaveState();
        pText->m_RichText = richText;
        changed = true;
    }

    ImGui::Spacing();
    ImGui::TextUnformatted("Paragraph");
    const char* apHorizontalAlignment[] = { "Left", "Center", "Right" };
    int horizontal = static_cast<int>(pText->m_HorizontalAlignment);
    if (ImGui::Combo("Horizontal Alignment", &horizontal, apHorizontalAlignment, IM_ARRAYSIZE(apHorizontalAlignment)))
    {
        editor.SaveState();
        pText->m_HorizontalAlignment = static_cast<EUiTextAlignment>(horizontal);
        changed = true;
    }

    const char* apVerticalAlignment[] = { "Top", "Middle", "Bottom" };
    int vertical = static_cast<int>(pText->m_VerticalAlignment);
    if (ImGui::Combo("Vertical Alignment", &vertical, apVerticalAlignment, IM_ARRAYSIZE(apVerticalAlignment)))
    {
        editor.SaveState();
        pText->m_VerticalAlignment = static_cast<EUiTextVerticalAlignment>(vertical);
        changed = true;
    }

    const char* apOverflowOptions[] = { "Wrap", "Truncate" };
    int horizontalOverflow = static_cast<int>(pText->m_HorizontalOverflow);
    if (ImGui::Combo("Horizontal Overflow", &horizontalOverflow, apOverflowOptions, IM_ARRAYSIZE(apOverflowOptions)))
    {
        editor.SaveState();
        pText->m_HorizontalOverflow = static_cast<EUiTextOverflow>(horizontalOverflow);
        changed = true;
    }

    int verticalOverflow = static_cast<int>(pText->m_VerticalOverflow);
    if (ImGui::Combo("Vertical Overflow", &verticalOverflow, apOverflowOptions, IM_ARRAYSIZE(apOverflowOptions)))
    {
        editor.SaveState();
        pText->m_VerticalOverflow = static_cast<EUiTextOverflow>(verticalOverflow);
        changed = true;
    }

    bool bestFit = pText->m_BestFit;
    if (ImGui::Checkbox("Best Fit", &bestFit))
    {
        editor.SaveState();
        pText->m_BestFit = bestFit;
        changed = true;
    }
    changed |= EditGuiColor4(editor, "Color", pText->m_Color);

    SMaterialPickerState& matPicker = editor.m_Ui.m_MaterialPicker;
    if (matPicker.m_NeedsUpdate)
    {
        matPicker.m_vMaterialPaths = GetAllMaterialsInProject(editor.m_ProjectPath);
        matPicker.m_vMaterialPaths.insert(matPicker.m_vMaterialPaths.begin(), "None (Material)");
        matPicker.m_vDisplayNames.clear();
        matPicker.m_vMaterialNames.clear();

        for (const auto& matPath : matPicker.m_vMaterialPaths)
        {
            matPicker.m_vDisplayNames.push_back((matPath == "None" || matPath == "None (Material)")
                                                    ? "None (Material)"
                                                    : std::filesystem::path(matPath).filename().generic_string());
        }
        for (const auto& displayName : matPicker.m_vDisplayNames)
        {
            matPicker.m_vMaterialNames.push_back(displayName.c_str());
        }
        matPicker.m_NeedsUpdate = false;
    }

    int selectedMaterialIdx = 0;
    if (!pText->m_Material.empty() && pText->m_Material != "None" && pText->m_Material != "None (Material)")
    {
        const std::string matFilename = std::filesystem::path(pText->m_Material).filename().generic_string();
        bool foundInMaterials = false;
        for (size_t i = 1; i < matPicker.m_vMaterialPaths.size(); ++i)
        {
            if (matPicker.m_vMaterialPaths[i] == pText->m_Material ||
                std::filesystem::path(matPicker.m_vMaterialPaths[i]).filename().generic_string() == matFilename)
            {
                selectedMaterialIdx = static_cast<int>(i);
                foundInMaterials = true;
                break;
            }
        }
        if (!foundInMaterials)
        {
            matPicker.m_vMaterialPaths.push_back(pText->m_Material);
            matPicker.m_vDisplayNames.push_back(matFilename.empty() ? pText->m_Material : matFilename);
            matPicker.m_vMaterialNames.clear();
            for (const auto& displayName : matPicker.m_vDisplayNames)
            {
                matPicker.m_vMaterialNames.push_back(displayName.c_str());
            }
            selectedMaterialIdx = static_cast<int>(matPicker.m_vMaterialPaths.size()) - 1;
        }
    }

    if (!matPicker.m_vMaterialNames.empty())
    {
        if (ImGui::Combo("Material", &selectedMaterialIdx, matPicker.m_vMaterialNames.data(),
                         static_cast<int>(matPicker.m_vMaterialNames.size())))
        {
            editor.SaveState();
            if (selectedMaterialIdx <= 0 || selectedMaterialIdx >= static_cast<int>(matPicker.m_vMaterialPaths.size()))
            {
                pText->m_Material = "None (Material)";
            }
            else
            {
                pText->m_Material = matPicker.m_vMaterialPaths[static_cast<size_t>(selectedMaterialIdx)];
            }
            changed = true;
        }
        if (selectedMaterialIdx > 0 && selectedMaterialIdx < static_cast<int>(matPicker.m_vMaterialPaths.size()) &&
            ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s", matPicker.m_vMaterialPaths[static_cast<size_t>(selectedMaterialIdx)].c_str());
        }
        ImGui::SameLine();
        if (ImGui::Button("...##BrowseUiMaterial"))
        {
            const std::string browsedMaterial =
                BrowseForFileDialog("Material Files (*.mtl)", "Material Files (*.mtl)\0*.mtl\0All Files (*.*)\0*.*\0");
            if (!browsedMaterial.empty())
            {
                editor.SaveState();
                pText->m_Material = browsedMaterial;
                matPicker.m_NeedsUpdate = true;
                changed = true;
            }
        }
    }

    if (changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawUiComponent(CEditor& editor, CEntity& entity, CUiComponent* pUi)
{
    if (!pUi)
    {
        return;
    }

    bool changed = false;

    const char* apWidgetTypes[] = { "Button", "Inputfield", "Combo" };
    int currentType = static_cast<int>(pUi->m_WidgetType);
    if (ImGui::Combo("Widget Type", &currentType, apWidgetTypes, IM_ARRAYSIZE(apWidgetTypes)))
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
        if (ImGui::Checkbox("Interactable", &interactable))
        {
            editor.SaveState();
            pUi->m_Interactable = interactable;
            changed = true;
        }

        const char* apTransitionOptions[] = { "None", "Color Tint" };
        int transition = static_cast<int>(pUi->m_Transition);
        if (ImGui::Combo("Transition", &transition, apTransitionOptions, IM_ARRAYSIZE(apTransitionOptions)))
        {
            editor.SaveState();
            pUi->m_Transition = static_cast<EGuiButtonTransition>(transition);
            changed = true;
        }

        const char* apTargetGraphics[] = { "Button Background" };
        int targetGraphic = 0;
        ImGui::BeginDisabled();
        ImGui::Combo("Target Graphic", &targetGraphic, apTargetGraphics, IM_ARRAYSIZE(apTargetGraphics));
        ImGui::EndDisabled();

        ImGui::BeginDisabled(pUi->m_Transition == EGuiButtonTransition::NONE);
        changed |= EditGuiColor4(editor, "Normal Color", pUi->m_NormalColor);
        changed |= EditGuiColor4(editor, "Highlighted Color", pUi->m_HighlightedColor);
        changed |= EditGuiColor4(editor, "Pressed Color", pUi->m_PressedColor);
        changed |= EditGuiColor4(editor, "Selected Color", pUi->m_SelectedColor);
        changed |= EditGuiColor4(editor, "Disabled Color", pUi->m_DisabledColor);

        float colorMultiplier = pUi->m_ColorMultiplier;
        const bool colorMultChanged = ImGui::SliderFloat("Color Multiplier", &colorMultiplier, 0.0f, 2.0f, "%.2f");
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
        const bool fadeDurationChanged = ImGui::SliderFloat("Fade Duration", &fadeDuration, 0.0f, 1.0f, "%.2f s");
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
        const char* apNavigationOptions[] = { "Automatic", "None" };
        int navigation = static_cast<int>(pUi->m_Navigation);
        if (ImGui::Combo("Navigation", &navigation, apNavigationOptions, IM_ARRAYSIZE(apNavigationOptions)))
        {
            editor.SaveState();
            pUi->m_Navigation = static_cast<EGuiButtonNavigation>(navigation);
            changed = true;
        }
        if (ImGui::Button("Visualize", ImVec2(-1.0f, 0.0f)))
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
        const bool phChanged = ImGui::InputText("Placeholder", aPhBuf, sizeof(aPhBuf));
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
        ImGui::TextDisabled("Combo Items");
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
        if (ImGui::Button("+ Add Item", ImVec2(-1.0f, 0.0f)))
        {
            editor.SaveState();
            pUi->m_vItems.push_back("New Item " + std::to_string(pUi->m_vItems.size() + 1));
            changed = true;
        }
        if (!pUi->m_vItems.empty())
        {
            int sel = std::clamp(pUi->m_SelectedIndex, 0, static_cast<int>(pUi->m_vItems.size()) - 1);
            const bool selChanged =
                ImGui::SliderInt("Selected Index", &sel, 0, static_cast<int>(pUi->m_vItems.size()) - 1);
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
        ImGui::TextDisabled("Clicks in Play Mode: %d", pUi->m_RuntimeDesc.m_ClickCount);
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

namespace
{
    bool DrawLayoutPaddingEditor(CEditor& editor, SUiLayoutPadding& padding)
    {
        bool changed = false;
        float aPad[4] = { padding.m_Left, padding.m_Right, padding.m_Top, padding.m_Bottom };
        if (ImGui::DragFloat4("Padding (L, R, T, B)", aPad, 1.0f, 0.0f, 2048.0f, "%.0f"))
        {
            padding.m_Left = std::max(0.0f, aPad[0]);
            padding.m_Right = std::max(0.0f, aPad[1]);
            padding.m_Top = std::max(0.0f, aPad[2]);
            padding.m_Bottom = std::max(0.0f, aPad[3]);
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
        return changed;
    }

    bool DrawChildAlignmentCombo(CEditor& editor, EUiLayoutChildAlignment& alignment)
    {
        const char* apAlignments[] = { "Upper Left",   "Upper Center", "Upper Right",  "Middle Left", "Middle Center",
                                       "Middle Right", "Lower Left",   "Lower Center", "Lower Right" };
        int current = static_cast<int>(alignment);
        if (ImGui::Combo("Child Alignment", &current, apAlignments, IM_ARRAYSIZE(apAlignments)))
        {
            editor.SaveState();
            alignment = static_cast<EUiLayoutChildAlignment>(current);
            return true;
        }
        return false;
    }
} // anonymous

void CComponentUIHelper::DrawSliderComponent(CEditor& editor, CSliderComponent* pSlider)
{
    if (!pSlider)
    {
        return;
    }

    bool changed = false;
    if (ImGui::Checkbox("Interactable", &pSlider->m_Interactable))
    {
        editor.SaveState();
        changed = true;
    }
    if (ImGui::Checkbox("Raycast Target", &pSlider->m_RaycastTarget))
    {
        editor.SaveState();
        changed = true;
    }

    const char* apDirections[] = { "Left To Right", "Right To Left", "Bottom To Top", "Top To Bottom" };
    int dir = static_cast<int>(pSlider->m_Direction);
    if (ImGui::Combo("Direction", &dir, apDirections, IM_ARRAYSIZE(apDirections)))
    {
        editor.SaveState();
        pSlider->m_Direction = static_cast<EUiSliderDirection>(dir);
        changed = true;
    }

    if (ImGui::DragFloat("Min Value", &pSlider->m_MinValue, 0.1f))
    {
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    if (ImGui::DragFloat("Max Value", &pSlider->m_MaxValue, 0.1f))
    {
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    if (ImGui::Checkbox("Whole Numbers", &pSlider->m_WholeNumbers))
    {
        editor.SaveState();
        if (pSlider->m_WholeNumbers)
        {
            pSlider->m_Value = std::round(pSlider->m_Value);
        }
        changed = true;
    }

    const float minVal = std::min(pSlider->m_MinValue, pSlider->m_MaxValue);
    const float maxVal = std::max(pSlider->m_MinValue, pSlider->m_MaxValue);
    if (ImGui::SliderFloat("Value", &pSlider->m_Value, minVal, maxVal, pSlider->m_WholeNumbers ? "%.0f" : "%.2f"))
    {
        if (pSlider->m_WholeNumbers)
        {
            pSlider->m_Value = std::round(pSlider->m_Value);
        }
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    changed |= EditGuiColor4(editor, "Background Color", pSlider->m_BackgroundColor);
    changed |= EditGuiColor4(editor, "Fill Color", pSlider->m_FillColor);
    changed |= EditGuiColor4(editor, "Handle Color", pSlider->m_HandleColor);
    changed |= EditGuiColor4(editor, "Disabled Color", pSlider->m_DisabledColor);

    char aActionBuf[256] = {};
    std::snprintf(aActionBuf, sizeof(aActionBuf), "%s", pSlider->m_OnValueChangedAction.c_str());
    if (ImGui::InputText("On Value Changed Action", aActionBuf, sizeof(aActionBuf)))
    {
        pSlider->m_OnValueChangedAction = aActionBuf;
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    if (changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawToggleComponent(CEditor& editor, CToggleComponent* pToggle)
{
    if (!pToggle)
    {
        return;
    }

    bool changed = false;
    if (ImGui::Checkbox("Interactable", &pToggle->m_Interactable))
    {
        editor.SaveState();
        changed = true;
    }
    if (ImGui::Checkbox("Raycast Target", &pToggle->m_RaycastTarget))
    {
        editor.SaveState();
        changed = true;
    }
    if (ImGui::Checkbox("Is On", &pToggle->m_IsOn))
    {
        editor.SaveState();
        changed = true;
    }

    char aLabelBuf[256] = {};
    std::snprintf(aLabelBuf, sizeof(aLabelBuf), "%s", pToggle->m_Label.c_str());
    if (ImGui::InputText("Label", aLabelBuf, sizeof(aLabelBuf)))
    {
        pToggle->m_Label = aLabelBuf;
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    if (ImGui::DragInt("Font Size", &pToggle->m_FontSize, 1.0f, 8, 128))
    {
        pToggle->m_FontSize = std::clamp(pToggle->m_FontSize, 8, 128);
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    changed |= EditGuiColor4(editor, "Box Color", pToggle->m_BoxColor);
    changed |= EditGuiColor4(editor, "Checkmark Color", pToggle->m_CheckmarkColor);
    changed |= EditGuiColor4(editor, "Label Color", pToggle->m_LabelColor);
    changed |= EditGuiColor4(editor, "Disabled Color", pToggle->m_DisabledColor);

    char aActionBuf[256] = {};
    std::snprintf(aActionBuf, sizeof(aActionBuf), "%s", pToggle->m_OnValueChangedAction.c_str());
    if (ImGui::InputText("On Value Changed Action", aActionBuf, sizeof(aActionBuf)))
    {
        pToggle->m_OnValueChangedAction = aActionBuf;
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    if (changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawProgressBarComponent(CEditor& editor, CProgressBarComponent* pProgressBar)
{
    if (!pProgressBar)
    {
        return;
    }

    bool changed = false;
    if (ImGui::Checkbox("Raycast Target", &pProgressBar->m_RaycastTarget))
    {
        editor.SaveState();
        changed = true;
    }

    const char* apDirections[] = { "Left To Right", "Right To Left", "Bottom To Top", "Top To Bottom" };
    int dir = static_cast<int>(pProgressBar->m_Direction);
    if (ImGui::Combo("Direction", &dir, apDirections, IM_ARRAYSIZE(apDirections)))
    {
        editor.SaveState();
        pProgressBar->m_Direction = static_cast<EUiSliderDirection>(dir);
        changed = true;
    }

    if (ImGui::DragFloat("Min Value", &pProgressBar->m_MinValue, 0.1f))
    {
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    if (ImGui::DragFloat("Max Value", &pProgressBar->m_MaxValue, 0.1f))
    {
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    const float minVal = std::min(pProgressBar->m_MinValue, pProgressBar->m_MaxValue);
    const float maxVal = std::max(pProgressBar->m_MinValue, pProgressBar->m_MaxValue);
    if (ImGui::SliderFloat("Value", &pProgressBar->m_Value, minVal, maxVal, "%.1f"))
    {
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    if (ImGui::Checkbox("Show Percentage Text", &pProgressBar->m_ShowPercentageText))
    {
        editor.SaveState();
        changed = true;
    }

    changed |= EditGuiColor4(editor, "Background Color", pProgressBar->m_BackgroundColor);
    changed |= EditGuiColor4(editor, "Fill Color", pProgressBar->m_FillColor);
    changed |= EditGuiColor4(editor, "Border Color", pProgressBar->m_BorderColor);
    changed |= EditGuiColor4(editor, "Text Color", pProgressBar->m_TextColor);

    if (changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawScrollViewComponent(CEditor& editor, CScrollViewComponent* pScrollView)
{
    if (!pScrollView)
    {
        return;
    }

    bool changed = false;
    if (ImGui::Checkbox("Raycast Target", &pScrollView->m_RaycastTarget))
    {
        editor.SaveState();
        changed = true;
    }
    if (ImGui::Checkbox("Horizontal", &pScrollView->m_Horizontal))
    {
        editor.SaveState();
        changed = true;
    }
    if (ImGui::Checkbox("Vertical", &pScrollView->m_Vertical))
    {
        editor.SaveState();
        changed = true;
    }

    if (ImGui::DragFloat("Scroll Sensitivity", &pScrollView->m_ScrollSensitivity, 0.5f, 1.0f, 500.0f, "%.1f"))
    {
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    float aContentSize[2] = { pScrollView->m_ContentSize.x, pScrollView->m_ContentSize.y };
    if (ImGui::DragFloat2("Content Size", aContentSize, 1.0f, 10.0f, 16384.0f, "%.0f"))
    {
        pScrollView->m_ContentSize = { std::max(10.0f, aContentSize[0]), std::max(10.0f, aContentSize[1]) };
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    float aScrollOffset[2] = { pScrollView->m_ScrollOffset.x, pScrollView->m_ScrollOffset.y };
    if (ImGui::DragFloat2("Scroll Offset", aScrollOffset, 1.0f, 0.0f, 16384.0f, "%.1f"))
    {
        pScrollView->m_ScrollOffset = { std::max(0.0f, aScrollOffset[0]), std::max(0.0f, aScrollOffset[1]) };
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    if (ImGui::Checkbox("Show Horizontal Scrollbar", &pScrollView->m_ShowHorizontalScrollbar))
    {
        editor.SaveState();
        changed = true;
    }
    if (ImGui::Checkbox("Show Vertical Scrollbar", &pScrollView->m_ShowVerticalScrollbar))
    {
        editor.SaveState();
        changed = true;
    }

    changed |= EditGuiColor4(editor, "Background Color", pScrollView->m_BackgroundColor);
    changed |= EditGuiColor4(editor, "Scrollbar Track Color", pScrollView->m_ScrollbarTrackColor);
    changed |= EditGuiColor4(editor, "Scrollbar Thumb Color", pScrollView->m_ScrollbarThumbColor);

    if (changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawHorizontalLayoutComponent(CEditor& editor, CHorizontalLayoutComponent* pLayout)
{
    if (!pLayout)
    {
        return;
    }

    bool changed = false;
    changed |= DrawLayoutPaddingEditor(editor, pLayout->m_Padding);

    if (ImGui::DragFloat("Spacing", &pLayout->m_Spacing, 0.5f, -512.0f, 2048.0f, "%.1f"))
    {
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    changed |= DrawChildAlignmentCombo(editor, pLayout->m_ChildAlignment);

    if (ImGui::Checkbox("Reverse Arrangement", &pLayout->m_ReverseArrangement))
    {
        editor.SaveState();
        changed = true;
    }

    ImGui::TextUnformatted("Control Child Size");
    ImGui::PushID("h_ctrl");
    if (ImGui::Checkbox("Width", &pLayout->m_ChildControlWidth))
    {
        editor.SaveState();
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Height", &pLayout->m_ChildControlHeight))
    {
        editor.SaveState();
        changed = true;
    }
    ImGui::PopID();

    ImGui::TextUnformatted("Use Child Scale");
    ImGui::PushID("h_scale");
    if (ImGui::Checkbox("Width", &pLayout->m_ChildScaleWidth))
    {
        editor.SaveState();
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Height", &pLayout->m_ChildScaleHeight))
    {
        editor.SaveState();
        changed = true;
    }
    ImGui::PopID();

    ImGui::TextUnformatted("Child Force Expand");
    ImGui::PushID("h_expand");
    if (ImGui::Checkbox("Width", &pLayout->m_ChildForceExpandWidth))
    {
        editor.SaveState();
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Height", &pLayout->m_ChildForceExpandHeight))
    {
        editor.SaveState();
        changed = true;
    }
    ImGui::PopID();

    if (changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawVerticalLayoutComponent(CEditor& editor, CVerticalLayoutComponent* pLayout)
{
    if (!pLayout)
    {
        return;
    }

    bool changed = false;
    changed |= DrawLayoutPaddingEditor(editor, pLayout->m_Padding);

    if (ImGui::DragFloat("Spacing", &pLayout->m_Spacing, 0.5f, -512.0f, 2048.0f, "%.1f"))
    {
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    changed |= DrawChildAlignmentCombo(editor, pLayout->m_ChildAlignment);

    if (ImGui::Checkbox("Reverse Arrangement", &pLayout->m_ReverseArrangement))
    {
        editor.SaveState();
        changed = true;
    }

    ImGui::TextUnformatted("Control Child Size");
    ImGui::PushID("v_ctrl");
    if (ImGui::Checkbox("Width", &pLayout->m_ChildControlWidth))
    {
        editor.SaveState();
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Height", &pLayout->m_ChildControlHeight))
    {
        editor.SaveState();
        changed = true;
    }
    ImGui::PopID();

    ImGui::TextUnformatted("Use Child Scale");
    ImGui::PushID("v_scale");
    if (ImGui::Checkbox("Width", &pLayout->m_ChildScaleWidth))
    {
        editor.SaveState();
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Height", &pLayout->m_ChildScaleHeight))
    {
        editor.SaveState();
        changed = true;
    }
    ImGui::PopID();

    ImGui::TextUnformatted("Child Force Expand");
    ImGui::PushID("v_expand");
    if (ImGui::Checkbox("Width", &pLayout->m_ChildForceExpandWidth))
    {
        editor.SaveState();
        changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Height", &pLayout->m_ChildForceExpandHeight))
    {
        editor.SaveState();
        changed = true;
    }
    ImGui::PopID();

    if (changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawCanvasGroupComponent(CEditor& editor, CCanvasGroupComponent* pGroup)
{
    if (!pGroup)
    {
        return;
    }

    bool changed = false;
    if (ImGui::SliderFloat("Alpha", &pGroup->m_Alpha, 0.0f, 1.0f, "%.2f"))
    {
        pGroup->m_Alpha = std::clamp(pGroup->m_Alpha, 0.0f, 1.0f);
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    if (ImGui::Checkbox("Interactable", &pGroup->m_Interactable))
    {
        editor.SaveState();
        changed = true;
    }
    if (ImGui::Checkbox("Blocks Raycasts", &pGroup->m_BlocksRaycasts))
    {
        editor.SaveState();
        changed = true;
    }
    if (ImGui::Checkbox("Ignore Parent Groups", &pGroup->m_IgnoreParentGroups))
    {
        editor.SaveState();
        changed = true;
    }

    if (changed)
    {
        editor.m_SceneDirty = true;
    }
}

void CComponentUIHelper::DrawGridLayoutComponent(CEditor& editor, CGridLayoutComponent* pLayout)
{
    if (!pLayout)
    {
        return;
    }

    bool changed = false;
    changed |= DrawLayoutPaddingEditor(editor, pLayout->m_Padding);

    float aCellSize[2] = { pLayout->m_CellSize.x, pLayout->m_CellSize.y };
    if (ImGui::DragFloat2("Cell Size", aCellSize, 1.0f, 1.0f, 4096.0f, "%.0f"))
    {
        pLayout->m_CellSize = { std::max(1.0f, aCellSize[0]), std::max(1.0f, aCellSize[1]) };
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    float aSpacing[2] = { pLayout->m_Spacing.x, pLayout->m_Spacing.y };
    if (ImGui::DragFloat2("Spacing", aSpacing, 0.5f, -512.0f, 2048.0f, "%.1f"))
    {
        pLayout->m_Spacing = { aSpacing[0], aSpacing[1] };
        changed = true;
    }
    if (ImGui::IsItemActivated())
    {
        editor.SaveState();
    }

    const char* apCorners[] = { "Upper Left", "Upper Right", "Lower Left", "Lower Right" };
    int corner = static_cast<int>(pLayout->m_StartCorner);
    if (ImGui::Combo("Start Corner", &corner, apCorners, IM_ARRAYSIZE(apCorners)))
    {
        editor.SaveState();
        pLayout->m_StartCorner = static_cast<EUiGridStartCorner>(corner);
        changed = true;
    }

    const char* apAxes[] = { "Horizontal", "Vertical" };
    int axis = static_cast<int>(pLayout->m_StartAxis);
    if (ImGui::Combo("Start Axis", &axis, apAxes, IM_ARRAYSIZE(apAxes)))
    {
        editor.SaveState();
        pLayout->m_StartAxis = static_cast<EUiGridStartAxis>(axis);
        changed = true;
    }

    changed |= DrawChildAlignmentCombo(editor, pLayout->m_ChildAlignment);

    const char* apConstraints[] = { "Flexible", "Fixed Column Count", "Fixed Row Count" };
    int constraint = static_cast<int>(pLayout->m_Constraint);
    if (ImGui::Combo("Constraint", &constraint, apConstraints, IM_ARRAYSIZE(apConstraints)))
    {
        editor.SaveState();
        pLayout->m_Constraint = static_cast<EUiGridConstraint>(constraint);
        changed = true;
    }

    if (pLayout->m_Constraint != EUiGridConstraint::FLEXIBLE)
    {
        if (ImGui::DragInt("Constraint Count", &pLayout->m_ConstraintCount, 1.0f, 1, 256))
        {
            pLayout->m_ConstraintCount = std::max(1, pLayout->m_ConstraintCount);
            changed = true;
        }
        if (ImGui::IsItemActivated())
        {
            editor.SaveState();
        }
    }

    if (changed)
    {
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
        drawRowLabel("Mass");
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

        drawRowLabel("Drag");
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

        drawRowLabel("Angular Drag");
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

        drawRowLabel("Use Gravity");
        if (ImGui::Checkbox("##RbUseGravity", &pBody->m_UseGravity))
        {
            editor.SaveState();
            changed = true;
        }

        if (pBody->m_UseGravity)
        {
            drawRowLabel("Gravity Scale");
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

        drawRowLabel("Is Kinematic");
        if (ImGui::Checkbox("##RbIsKinematic", &pBody->m_IsKinematic))
        {
            editor.SaveState();
            changed = true;
        }

        drawRowLabel("Interpolate");
        ImGui::SetNextItemWidth(-FLT_MIN);
        const char* apInterpolateModes[] = { "None", "Interpolate", "Extrapolate" };
        int interpolateMode = static_cast<int>(pBody->m_Interpolate);
        if (ImGui::Combo("##RbInterpolate", &interpolateMode, apInterpolateModes, IM_ARRAYSIZE(apInterpolateModes)))
        {
            editor.SaveState();
            pBody->m_Interpolate = static_cast<ERigidbodyInterpolate>(interpolateMode);
            changed = true;
        }

        drawRowLabel("Collision Detection");
        ImGui::SetNextItemWidth(-FLT_MIN);
        const char* apCollisionModes[] = { "Discrete", "Continuous", "Continuous Dynamic", "Continuous Speculative" };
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
            drawRowLabel("Freeze Position", 12.0f);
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

            drawRowLabel("Freeze Rotation", 12.0f);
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
            drawRowLabel("Speed", 12.0f);
            ImGui::SetNextItemWidth(-FLT_MIN);
            float speed = pBody->m_Velocity.length();
            ImGui::InputFloat("##RbInfoSpeed", &speed, 0.0f, 0.0f, "%g", ImGuiInputTextFlags_ReadOnly);

            drawRowLabel("Velocity", 12.0f);
            drawReadOnlyVec3("RbInfoVel", pBody->m_Velocity);

            drawRowLabel("Angular Velocity", 12.0f);
            drawReadOnlyVec3("RbInfoAngVel", pBody->m_AngularVelocity);

            drawRowLabel("Inertia Tensor", 12.0f);
            drawReadOnlyVec3("RbInfoInertia", inertia);

            drawRowLabel("Inertia Tensor Rotation", 12.0f);
            drawReadOnlyVec3("RbInfoInertiaRot", inertiaRotation);

            drawRowLabel("Local Center of Mass", 12.0f);
            drawReadOnlyVec3("RbInfoLocalCom", localCom);

            drawRowLabel("World Center of Mass", 12.0f);
            drawReadOnlyVec3("RbInfoWorldCom", worldCom);

            drawRowLabel("Sleep State", 12.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(pBody->m_IsSleeping ? "Sleeping" : "Awake");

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
