#include "editor/editor_multi_edit.h"

#include "application_plugin_bridge.h"
#include "editor/editor.h"
#include "engine/scene_runtime.h"
#include "entity.h"
#include "lighting.h"
#include "tex.h"

#include <cstddef>
#include <exception>
#include <memory>

namespace
{
    bool ApplyDiff(const nlohmann::json& before, const nlohmann::json& after, nlohmann::json& target)
    {
        if (before == after)
        {
            return false;
        }
        if (before.is_object() && after.is_object() && target.is_object())
        {
            bool changed = false;
            for (auto it = after.begin(); it != after.end(); ++it)
            {
                if (!target.contains(it.key()))
                {
                    continue;
                }
                if (!before.contains(it.key()))
                {
                    changed = target[it.key()] != it.value() || changed;
                    target[it.key()] = it.value();
                    continue;
                }
                changed = ApplyDiff(before[it.key()], it.value(), target[it.key()]) || changed;
            }
            return changed;
        }
        if (before.is_array() && after.is_array() && target.is_array() && before.size() == after.size() &&
            target.size() == after.size())
        {
            bool changed = false;
            for (size_t elementIndex = 0; elementIndex < after.size(); ++elementIndex)
            {
                changed = ApplyDiff(before[elementIndex], after[elementIndex], target[elementIndex]) || changed;
            }
            return changed;
        }
        if (target == after)
        {
            return false;
        }
        target = after;
        return true;
    }

    nlohmann::json SerializeComponent(const IComponent& component)
    {
        nlohmann::json data = nlohmann::json::object();
        try
        {
            component.Serialize(data);
        }
        catch (const std::exception&)
        {
            data = nlohmann::json::object();
        }
        return nlohmann::json{ { "enabled", component.m_Enabled }, { "data", std::move(data) } };
    }

    int CountType(const std::vector<std::string>& vTypeNames, const std::string& typeName, size_t endIndex)
    {
        int count = 0;
        for (size_t typeIndex = 0; typeIndex < endIndex && typeIndex < vTypeNames.size(); ++typeIndex)
        {
            count += vTypeNames[typeIndex] == typeName ? 1 : 0;
        }
        return count;
    }

    int FindNthOfType(const CComponentManager& components, const std::string& typeName, int occurrence)
    {
        int seen = 0;
        const std::vector<std::shared_ptr<IComponent>>& vComponents = components.GetAllComponents();
        for (size_t componentIndex = 0; componentIndex < vComponents.size(); ++componentIndex)
        {
            const std::shared_ptr<IComponent>& pComponent = vComponents[componentIndex];
            if (pComponent && pComponent->GetTypeName() == typeName)
            {
                if (seen == occurrence)
                {
                    return static_cast<int>(componentIndex);
                }
                ++seen;
            }
        }
        return -1;
    }

    int FindNthOfTypeInSnapshot(const SMultiEditSnapshot& snapshot, const std::string& typeName, int occurrence)
    {
        int seen = 0;
        for (size_t typeIndex = 0; typeIndex < snapshot.m_vTypeNames.size(); ++typeIndex)
        {
            if (snapshot.m_vTypeNames[typeIndex] == typeName)
            {
                if (seen == occurrence)
                {
                    return static_cast<int>(typeIndex);
                }
                ++seen;
            }
        }
        return -1;
    }

    void RefreshComponentRuntime(CEditor& editor, CEntity& entity, EComponentType type, int entityIndex)
    {
        switch (type)
        {
            case COMPONENT_TRANSFORM:
                DispatchPluginEvent(PLUGIN_EVENT_TRANSFORM_CHANGED, entityIndex);
                CEntityTextureService::MarkEntityBoundsDirty(&entity);
                CEntityTextureService::MarkEntityUVDirty(&entity);
                break;
            case COMPONENT_MESH:
                quark::CSceneRuntime::RestoreEntityModel(entity, editor.m_Assets);
                break;
            case COMPONENT_MATERIAL:
                quark::CSceneRuntime::RestoreEntityMaterial(entity, editor.m_Assets);
                CEntityTextureService::MarkEntityUVDirty(&entity);
                break;
            default:
                break;
        }
    }

    void ReleaseLight(CEditor& editor, IComponent& component, Shader shader)
    {
        if (component.GetType() != COMPONENT_LIGHT)
        {
            return;
        }
        auto& light = static_cast<CLightComponent&>(component);
        if (light.m_Created)
        {
            light.m_Light.m_Enabled = false;
            if (light.m_Light.m_Id != -1)
            {
                UpdateLighting(shader, light.m_Light);
                editor.m_Lights.Free(light.m_Light.m_Id);
            }
        }
    }

    void MirrorAddedAndRemoved(CEditor& editor, const SMultiEditSnapshot& before, const SMultiEditSnapshot& after,
                               CEntity& target, int targetIndex, Shader shader)
    {
        CComponentManager* pComponents = target.GetComponents();
        if (!pComponents)
        {
            return;
        }
        for (size_t typeIndex = 0; typeIndex < before.m_vTypeNames.size(); ++typeIndex)
        {
            const std::string& typeName = before.m_vTypeNames[typeIndex];
            const int occurrence = CountType(before.m_vTypeNames, typeName, typeIndex);
            if (occurrence < CountType(after.m_vTypeNames, typeName, after.m_vTypeNames.size()))
            {
                continue;
            }
            const int removeIndex = FindNthOfType(*pComponents, typeName, occurrence);
            if (removeIndex < 0)
            {
                continue;
            }
            const std::shared_ptr<IComponent> pRemoved = pComponents->GetComponent(static_cast<size_t>(removeIndex));
            if (pRemoved)
            {
                ReleaseLight(editor, *pRemoved, shader);
            }
            pComponents->RemoveComponent(static_cast<size_t>(removeIndex));
        }
        for (size_t typeIndex = 0; typeIndex < after.m_vTypeNames.size(); ++typeIndex)
        {
            const std::string& typeName = after.m_vTypeNames[typeIndex];
            const int occurrence = CountType(after.m_vTypeNames, typeName, typeIndex);
            if (occurrence < CountType(before.m_vTypeNames, typeName, before.m_vTypeNames.size()) ||
                FindNthOfType(*pComponents, typeName, occurrence) >= 0)
            {
                continue;
            }
            std::shared_ptr<IComponent> pAdded = editor.m_ComponentFactories.Create(typeName);
            if (!pAdded)
            {
                continue;
            }
            const nlohmann::json& snapshot = after.m_vComponents[typeIndex];
            try
            {
                pAdded->Deserialize(snapshot["data"]);
            }
            catch (const std::exception&)
            {
                continue;
            }
            pAdded->m_Enabled = snapshot.value("enabled", true);
            const EComponentType addedType = pAdded->GetType();
            pComponents->AddComponent(std::move(pAdded));
            if (addedType == COMPONENT_LIGHT)
            {
                quark::CSceneRuntime::ResetEntityLightRuntime(target);
            }
            RefreshComponentRuntime(editor, target, addedType, targetIndex);
        }
    }

    void MirrorChanges(CEditor& editor, const SMultiEditSnapshot& before, const SMultiEditSnapshot& after,
                       CEntity& target, int targetIndex)
    {
        CComponentManager* pComponents = target.GetComponents();
        if (!pComponents)
        {
            return;
        }
        for (size_t typeIndex = 0; typeIndex < after.m_vTypeNames.size(); ++typeIndex)
        {
            const std::string& typeName = after.m_vTypeNames[typeIndex];
            const int occurrence = CountType(after.m_vTypeNames, typeName, typeIndex);
            const int beforeIndex = FindNthOfTypeInSnapshot(before, typeName, occurrence);
            if (beforeIndex < 0 ||
                before.m_vComponents[static_cast<size_t>(beforeIndex)] == after.m_vComponents[typeIndex])
            {
                continue;
            }
            const int targetComponentIndex = FindNthOfType(*pComponents, typeName, occurrence);
            if (targetComponentIndex < 0)
            {
                continue;
            }
            const std::shared_ptr<IComponent> pComponent =
                pComponents->GetComponent(static_cast<size_t>(targetComponentIndex));
            if (!pComponent)
            {
                continue;
            }
            nlohmann::json current = SerializeComponent(*pComponent);
            if (!ApplyDiff(before.m_vComponents[static_cast<size_t>(beforeIndex)], after.m_vComponents[typeIndex],
                           current))
            {
                continue;
            }
            const nlohmann::json previous = SerializeComponent(*pComponent);
            try
            {
                pComponent->Deserialize(current["data"]);
            }
            catch (const std::exception&)
            {
                pComponent->Deserialize(previous["data"]);
                continue;
            }
            pComponent->m_Enabled = current.value("enabled", pComponent->m_Enabled);
            if (pComponent->GetType() == COMPONENT_TRANSFORM)
            {
                static_cast<CTransformComponent&>(*pComponent).ClearLocalMatrixOverride();
            }
            RefreshComponentRuntime(editor, target, pComponent->GetType(), targetIndex);
        }
    }
} // anonymous

bool CMultiEdit::IsActive(const CEditor& editor)
{
    return editor.m_Scene.m_vSelectedEntities.size() > 1 && editor.m_Scene.m_Selected >= 0 &&
        editor.m_Scene.m_Selected < static_cast<int>(editor.m_Scene.m_vEntities.size());
}

SMultiEditSnapshot CMultiEdit::Capture(const CEditor& editor)
{
    SMultiEditSnapshot snapshot;
    if (!IsActive(editor))
    {
        return snapshot;
    }
    snapshot.m_PrimaryIndex = editor.m_Scene.m_Selected;
    const CComponentManager* pComponents =
        editor.m_Scene.m_vEntities[static_cast<size_t>(snapshot.m_PrimaryIndex)].GetComponents();
    if (!pComponents)
    {
        return snapshot;
    }
    for (const std::shared_ptr<IComponent>& pComponent : pComponents->GetAllComponents())
    {
        if (pComponent)
        {
            snapshot.m_vTypeNames.push_back(pComponent->GetTypeName());
            snapshot.m_vComponents.push_back(SerializeComponent(*pComponent));
        }
    }
    return snapshot;
}

void CMultiEdit::Propagate(CEditor& editor, const SMultiEditSnapshot& before, Shader shader)
{
    if (before.m_PrimaryIndex < 0 || !IsActive(editor) || editor.m_Scene.m_Selected != before.m_PrimaryIndex)
    {
        return;
    }
    const SMultiEditSnapshot after = Capture(editor);
    if (after.m_vComponents == before.m_vComponents && after.m_vTypeNames == before.m_vTypeNames)
    {
        return;
    }
    const std::vector<int> vSelected = editor.m_Scene.m_vSelectedEntities;
    for (int targetIndex : vSelected)
    {
        if (targetIndex == before.m_PrimaryIndex || targetIndex < 0 ||
            targetIndex >= static_cast<int>(editor.m_Scene.m_vEntities.size()))
        {
            continue;
        }
        CEntity& target = editor.m_Scene.m_vEntities[static_cast<size_t>(targetIndex)];
        if (after.m_vTypeNames != before.m_vTypeNames)
        {
            MirrorAddedAndRemoved(editor, before, after, target, targetIndex, shader);
        }
        MirrorChanges(editor, before, after, target, targetIndex);
    }
    editor.m_SceneDirty = true;
    editor.RequestSceneRedraw();
}
