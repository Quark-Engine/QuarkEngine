#include "editor/editor_components_ui.h"

#include "tex.h"
#include "editor/editor_scene_drop.h"
#include "editor/editor_viewers.h"
#include "imgui.h"
#include "entity.h"
#include "editor/editor.h"
#include "language_manager.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#define lang CLanguageManager::Get()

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
