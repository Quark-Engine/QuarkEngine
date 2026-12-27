#include "editor/editor_entity_commands.h"

#include "editor/editor.h"
#include "editor/editor_state.h"
#include "editor/editor_hierarchy_utils.h"
#include "application_plugin_bridge.h"
#include "engine/scene_runtime.h"
#include "models.h"
#include "tex.h"
#include "imgui.h"

#include <algorithm>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
    std::optional<int> ParseCopyNumber(std::string_view digits)
    {
        constexpr size_t MAX_DIGITS = 9;
        int value = 0;
        const char* pEnd = digits.data() + digits.size();
        const std::from_chars_result result = std::from_chars(digits.data(), pEnd, value);
        if (digits.size() > MAX_DIGITS || result.ec != std::errc() || result.ptr != pEnd || value < 0)
        {
            return std::nullopt;
        }
        return value;
    }
} // anonymous

std::string CSceneEntityCommands::MakeDuplicateName(const CScene& scene, const std::string& name)
{
    std::string base = name;
    int number = 1;
    const size_t open = name.find(" (");
    if (open != std::string::npos && open + 2 < name.size() && name.back() == ')')
    {
        const std::string_view digits = std::string_view(name).substr(open + 2, name.size() - open - 3);
        if (const std::optional<int> parsed = digits.empty() ? 0 : ParseCopyNumber(digits))
        {
            base = name.substr(0, open);
            number = *parsed + 1;
        }
    }

    const std::string prefix = base + " (";
    std::unordered_set<int> usedNumbers;
    for (const CEntity& entity : scene.m_vEntities)
    {
        const std::string_view other = entity.m_Name;
        if (other.size() <= prefix.size() + 1 || other.back() != ')' || !other.starts_with(prefix))
        {
            continue;
        }
        const std::string_view digits = other.substr(prefix.size(), other.size() - prefix.size() - 1);
        if (const std::optional<int> used = ParseCopyNumber(digits); used && digits == std::to_string(*used))
        {
            usedNumbers.insert(*used);
        }
    }
    while (usedNumbers.contains(number))
    {
        ++number;
    }
    return prefix + std::to_string(number) + ")";
}

CEntity CSceneEntityCommands::CloneInstance(const CEntity& source, CScene& scene)
{
    CEntity copy = source;
    if (scene.m_pComponentRegistry)
    {
        copy.GetComponents()->CloneCustomComponents(*source.m_pComponents, *scene.m_pComponentRegistry);
    }
    CMeshComponent* pMesh = copy.GetMeshComponent();
    if (pMesh)
    {
        pMesh->m_Model = {};
        pMesh->m_OwnsModelInstance = false;
        pMesh->m_OwnsMaterials = false;

        if (pMesh->m_pAsset &&
            (pMesh->m_pAsset->m_IsProcedural ? static_cast<bool>(pMesh->m_pAsset->pfnGenerator)
                                             : !pMesh->m_pAsset->m_FilePath.empty()))
        {
            CSharedModelCache::Acquire(*pMesh->m_pAsset, pMesh->m_Segments, pMesh->m_Model);
            pMesh->m_OwnsModelInstance = pMesh->m_Model.meshes != nullptr;
            CEntityTextureService::StoreUV(&copy);
            CEntityTextureService::StoreMaterialTextures(&copy);
            CMeshOverrideService::Apply(copy);
            CEntityTextureService::RefreshEntityRenderState(copy);
        }
    }

    if (auto pLight = copy.GetLightComponent())
    {
        const int lightType = pLight->m_Light.m_Light.type;
        pLight->m_Created = false;
        pLight->m_Light.m_Id = -1;
        pLight->m_Light.m_Light = {};
        pLight->m_Light.m_Light.type = lightType;
        pLight->m_Light.m_Light.enabled = pLight->m_Light.m_Enabled;
        pLight->m_Light.m_Light.color = pLight->m_Light.m_Color;
        pLight->m_Light.m_Light.position = pLight->m_Light.m_Position;
        pLight->m_Light.m_Light.target = pLight->m_Light.m_Target;
    }

    copy.m_Id = static_cast<int>(scene.m_vEntities.size());
    copy.m_Name = MakeDuplicateName(scene, copy.m_Name);
    return copy;
}

std::vector<int> CSceneEntityCommands::GetRootSelectedIndices(const CScene& scene)
{
    std::vector<int> vValid;
    std::unordered_set<int> selectedSet;

    if (!scene.m_vSelectedEntities.empty())
    {
        for (int idx : scene.m_vSelectedEntities)
        {
            if (idx >= 0 && idx < static_cast<int>(scene.m_vEntities.size()) && selectedSet.insert(idx).second)
            {
                vValid.push_back(idx);
            }
        }
    }
    else if (scene.m_Selected >= 0 && scene.m_Selected < static_cast<int>(scene.m_vEntities.size()))
    {
        vValid.push_back(scene.m_Selected);
        selectedSet.insert(scene.m_Selected);
    }

    std::vector<int> vRoots;
    vRoots.reserve(vValid.size());
    for (int idx : vValid)
    {
        bool hasSelectedAncestor = false;
        int parentIdx = scene.m_vEntities[idx].m_ParentId;
        int guard = 0;
        while (parentIdx >= 0 && parentIdx < static_cast<int>(scene.m_vEntities.size()) && guard++ < 128)
        {
            if (selectedSet.count(parentIdx) > 0)
            {
                hasSelectedAncestor = true;
                break;
            }
            parentIdx = scene.m_vEntities[parentIdx].m_ParentId;
        }
        if (!hasSelectedAncestor)
        {
            vRoots.push_back(idx);
        }
    }

    return vRoots;
}

namespace
{
    int CloneSubtreeRecursive(CScene& scene, int sourceIndex, int newParentId, std::vector<int>& vAllCreated,
                              std::unordered_map<int, int>& sourceToClone)
    {
        if (sourceIndex < 0 || sourceIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return -1;
        }

        const std::vector<int> vSourceChildren = GetEntityChildren(scene, sourceIndex);

        CEntity copy = CSceneEntityCommands::CloneInstance(scene.m_vEntities[sourceIndex], scene);
        copy.m_ParentId = newParentId;
        scene.m_vEntities.push_back(std::move(copy));
        const int createdIndex = static_cast<int>(scene.m_vEntities.size()) - 1;
        vAllCreated.push_back(createdIndex);
        sourceToClone[sourceIndex] = createdIndex;
        DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, createdIndex);

        for (int childIndex : vSourceChildren)
        {
            CloneSubtreeRecursive(scene, childIndex, createdIndex, vAllCreated, sourceToClone);
        }

        return createdIndex;
    }

    void RemapReferences(CScene& scene, const std::vector<int>& vAllCreated,
                         const std::unordered_map<int, int>& sourceToClone)
    {
        for (int createdIndex : vAllCreated)
        {
            CComponentManager* pComponents = scene.m_vEntities[createdIndex].GetComponents();
            if (!pComponents)
            {
                continue;
            }
            pComponents->ForEachEntityReference(
                [&sourceToClone](int& entityId)
                {
                    const auto it = sourceToClone.find(entityId);
                    if (it != sourceToClone.end())
                    {
                        entityId = it->second;
                    }
                });
        }
    }
} // anonymous

void CSceneEntityCommands::FinishCloning(CEditor& editor, const std::vector<int>& vAllCreated,
                                         const std::unordered_map<int, int>& sourceToClone)
{
    RemapReferences(editor.m_Scene, vAllCreated, sourceToClone);
    for (const int createdIndex : vAllCreated)
    {
        CEntity& entity = editor.m_Scene.m_vEntities[static_cast<size_t>(createdIndex)];
        if (entity.GetComponents()->GetComponentOfType<CText3DComponent>())
        {
            quark::CSceneRuntime::RestoreEntityModel(entity, editor.m_Assets);
        }
    }
}

void CSceneEntityCommands::Duplicate(CEditor& editor, CEntity* pEntity)
{
    if (!pEntity)
    {
        return;
    }
    const int sourceIndex = static_cast<int>(pEntity - editor.m_Scene.m_vEntities.data());
    if (sourceIndex < 0 || sourceIndex >= static_cast<int>(editor.m_Scene.m_vEntities.size()))
    {
        return;
    }

    editor.SaveState();
    const int parentId = editor.m_Scene.m_vEntities[sourceIndex].m_ParentId;
    std::vector<int> vAllCreated;
    std::unordered_map<int, int> sourceToClone;
    const int rootCreated = CloneSubtreeRecursive(editor.m_Scene, sourceIndex, parentId, vAllCreated, sourceToClone);
    FinishCloning(editor, vAllCreated, sourceToClone);
    if (rootCreated >= 0)
    {
        editor.m_Scene.MarkHierarchyDirty();
        editor.m_Scene.SelectEntity(rootCreated, false);
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
    }
}

void CSceneEntityCommands::DuplicateSelection(CEditor& editor)
{
    const std::vector<int> vRoots = GetRootSelectedIndices(editor.m_Scene);
    if (vRoots.empty())
    {
        return;
    }

    editor.SaveState();

    std::vector<int> vCreatedRoots;
    std::vector<int> vAllCreated;
    std::unordered_map<int, int> sourceToClone;
    vCreatedRoots.reserve(vRoots.size());
    for (int rootIndex : vRoots)
    {
        if (rootIndex < 0 || rootIndex >= static_cast<int>(editor.m_Scene.m_vEntities.size()))
        {
            continue;
        }
        const int parentId = editor.m_Scene.m_vEntities[rootIndex].m_ParentId;
        const int createdRoot = CloneSubtreeRecursive(editor.m_Scene, rootIndex, parentId, vAllCreated, sourceToClone);
        if (createdRoot >= 0)
        {
            vCreatedRoots.push_back(createdRoot);
        }
    }
    FinishCloning(editor, vAllCreated, sourceToClone);

    if (!vCreatedRoots.empty())
    {
        editor.m_Scene.MarkHierarchyDirty();
        editor.m_Scene.m_vSelectedEntities = vCreatedRoots;
        editor.m_Scene.m_Selected = vCreatedRoots.back();
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
    }
}

void CSceneEntityCommands::Erase(CEditor& editor, int index)
{
    EraseEntityAndDescendants(editor.m_Scene, index,
                              [&editor](CEntity& entity, int)
                              {
                                  if (auto pLight = entity.GetLightComponent(); pLight && pLight->m_Created)
                                  {
                                      pLight->m_Light.m_Enabled = false;
                                      editor.m_Lights.Free(pLight->m_Light.m_Id);
                                      pLight->m_Created = false;
                                      pLight->m_Light.m_Id = -1;
                                  }

                                  if (auto pMesh = entity.GetMeshComponent())
                                  {
                                      CEntityTextureService::RestoreModelTextures(&entity);
                                      pMesh->ReleaseOwnedResources();
                                  }
                              });
}

void CSceneEntityCommands::EraseSelection(CEditor& editor)
{
    const std::vector<int> vRoots = GetRootSelectedIndices(editor.m_Scene);
    if (vRoots.empty())
    {
        return;
    }

    EraseEntitiesAndDescendants(editor.m_Scene, vRoots,
                                [&editor](CEntity& entity, int)
                                {
                                    if (auto pLight = entity.GetLightComponent(); pLight && pLight->m_Created)
                                    {
                                        pLight->m_Light.m_Enabled = false;
                                        editor.m_Lights.Free(pLight->m_Light.m_Id);
                                        pLight->m_Created = false;
                                        pLight->m_Light.m_Id = -1;
                                    }

                                    if (auto pMesh = entity.GetMeshComponent())
                                    {
                                        CEntityTextureService::RestoreModelTextures(&entity);
                                        pMesh->ReleaseOwnedResources();
                                    }
                                });

    editor.m_SceneDirty = true;
    editor.RequestSceneRedraw();
}

void CSceneEntityCommands::DeleteSelection(CEditor& editor)
{
    if (GetRootSelectedIndices(editor.m_Scene).empty())
    {
        return;
    }
    if (editor.m_Preferences.m_ConfirmDelete)
    {
        editor.m_Ui.m_Modal.m_ShowDeleteConfirmation = true;
        return;
    }

    editor.SaveState();
    EraseSelection(editor);
}

int CSceneEntityCommands::GroupSelection(CEditor& editor)
{
    const std::vector<int> vRoots = GetRootSelectedIndices(editor.m_Scene);
    if (vRoots.empty())
    {
        return -1;
    }

    int commonParent = editor.m_Scene.m_vEntities[vRoots.front()].m_ParentId;
    for (size_t i = 1; i < vRoots.size(); ++i)
    {
        if (editor.m_Scene.m_vEntities[vRoots[i]].m_ParentId != commonParent)
        {
            commonParent = -1;
            break;
        }
    }

    editor.SaveState();

    const int groupIndex = CreateGroup(editor.m_Scene, "Group", commonParent);
    if (groupIndex < 0)
    {
        return -1;
    }

    for (int rootIndex : vRoots)
    {
        if (rootIndex != groupIndex)
        {
            MoveEntityToParent(editor.m_Scene, rootIndex, groupIndex);
        }
    }

    editor.m_Scene.SelectEntity(groupIndex, false);
    editor.m_SceneDirty = true;
    editor.RequestSceneRedraw();
    return groupIndex;
}
