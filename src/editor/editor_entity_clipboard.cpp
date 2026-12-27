#include "editor/editor_entity_clipboard.h"

#include "editor/editor.h"
#include "application_plugin_bridge.h"
#include "editor/editor_entity_commands.h"
#include "editor/editor_hierarchy_utils.h"

#include <unordered_map>
#include <vector>

namespace
{
    void AppendSubtree(const CScene& scene, int sourceIndex, int localParent,
                       std::vector<SEntityClipboardItem>& vClipboard)
    {
        if (sourceIndex < 0 || sourceIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return;
        }
        SEntityClipboardItem item;
        const CEntity& source = scene.m_vEntities[static_cast<size_t>(sourceIndex)];
        item.m_Entity = source;
        if (scene.m_pComponentRegistry)
        {
            item.m_Entity.GetComponents()->CloneCustomComponents(*source.m_pComponents, *scene.m_pComponentRegistry);
        }
        item.m_SourceIndex = sourceIndex;
        item.m_LocalParent = localParent;
        vClipboard.push_back(std::move(item));
        const int localIndex = static_cast<int>(vClipboard.size()) - 1;
        for (int childIndex : GetEntityChildren(scene, sourceIndex))
        {
            AppendSubtree(scene, childIndex, localIndex, vClipboard);
        }
    }
} // anonymous

void CEntityClipboard::Copy(CEditor& editor)
{
    const std::vector<int> vRoots = CSceneEntityCommands::GetRootSelectedIndices(editor.m_Scene);
    if (vRoots.empty())
    {
        return;
    }
    std::vector<SEntityClipboardItem>& vClipboard = editor.m_Ui.m_MeshEdit.m_vClipboard;
    vClipboard.clear();
    for (int rootIndex : vRoots)
    {
        AppendSubtree(editor.m_Scene, rootIndex, -1, vClipboard);
    }
}

void CEntityClipboard::Paste(CEditor& editor)
{
    const std::vector<SEntityClipboardItem>& vClipboard = editor.m_Ui.m_MeshEdit.m_vClipboard;
    if (vClipboard.empty())
    {
        return;
    }
    editor.SaveState();
    CScene& scene = editor.m_Scene;
    std::vector<int> vCreatedIndices(vClipboard.size(), -1);
    std::vector<int> vCreatedRoots;
    std::vector<int> vAllCreated;
    std::unordered_map<int, int> sourceToClone;
    for (size_t i = 0; i < vClipboard.size(); ++i)
    {
        const SEntityClipboardItem& item = vClipboard[i];
        CEntity clone = CSceneEntityCommands::CloneInstance(item.m_Entity, scene);
        if (item.m_LocalParent >= 0)
        {
            clone.m_ParentId = vCreatedIndices[static_cast<size_t>(item.m_LocalParent)];
        }
        else
        {
            const int parentId = item.m_Entity.m_ParentId;
            clone.m_ParentId = parentId >= 0 && parentId < static_cast<int>(scene.m_vEntities.size()) ? parentId : -1;
        }
        scene.m_vEntities.push_back(std::move(clone));
        const int createdIndex = static_cast<int>(scene.m_vEntities.size()) - 1;
        vCreatedIndices[i] = createdIndex;
        vAllCreated.push_back(createdIndex);
        sourceToClone[item.m_SourceIndex] = createdIndex;
        if (item.m_LocalParent < 0)
        {
            vCreatedRoots.push_back(createdIndex);
        }
        DispatchPluginEvent(PLUGIN_EVENT_ENTITY_CREATED, createdIndex);
    }
    CSceneEntityCommands::FinishCloning(editor, vAllCreated, sourceToClone);
    scene.MarkHierarchyDirty();
    scene.m_vSelectedEntities = vCreatedRoots;
    scene.m_Selected = vCreatedRoots.back();
    editor.m_SceneDirty = true;
    editor.RequestSceneRedraw();
}

bool CEntityClipboard::HasContent(const CEditor& editor)
{
    return !editor.m_Ui.m_MeshEdit.m_vClipboard.empty();
}
