#include "editor/editor_components_ui.h"

#include "tex.h"
#include "editor/editor_component_widgets.h"
#include "editor/editor_utils.h"
#include "imgui.h"
#include "text_mesh.h"
#include "models.h"
#include "entity.h"
#include "engine/physics_world.h"
#include "engine/transform.h"
#include "engine/scene_runtime.h"
#include "editor/editor.h"
#include "language_manager.h"

#include <algorithm>
#include <cfloat>
#include <filesystem>
#include <cstdio>
#include <string>
#include <vector>

#define lang CLanguageManager::Get()

using namespace component_widgets;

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
