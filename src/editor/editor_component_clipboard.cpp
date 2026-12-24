#include "editor/editor_component_clipboard.h"

#include "scripting/script_component.h"

#include <cstddef>
#include <exception>
#include <memory>
#include <utility>

namespace
{
    std::string FindScriptName(const IComponent& component)
    {
        return component.GetType() == COMPONENT_SCRIPT ? static_cast<const CScriptComponent&>(component).m_ScriptName
                                                       : std::string();
    }
} // anonymous

bool CComponentClipboard::IsEmpty() const
{
    return m_TypeName.empty();
}

const std::string& CComponentClipboard::GetTypeName() const
{
    return m_TypeName;
}

const std::string& CComponentClipboard::GetScriptName() const
{
    return m_ScriptName;
}

void CComponentClipboard::Copy(const IComponent& component, const CScene& scene)
{
    nlohmann::json data = nlohmann::json::object();
    component.Serialize(data);
    m_Data = std::move(data);
    m_TypeName = component.GetTypeName();
    m_ScriptName = FindScriptName(component);
    m_Enabled = component.m_Enabled;
    m_vReferences.clear();
    const std::shared_ptr<IComponent> pClone = CComponentManager::CanReferenceEntities(component.GetType())
        ? CComponentManager::CloneComponent(component)
        : nullptr;
    if (!pClone)
    {
        return;
    }
    pClone->ForEachEntityReference(
        [this, &scene](int& entityIndex)
        {
            SReference reference;
            if (entityIndex >= 0 && entityIndex < static_cast<int>(scene.m_vEntities.size()))
            {
                reference.m_EntityIndex = entityIndex;
                reference.m_EntityName = scene.m_vEntities[static_cast<size_t>(entityIndex)].m_Name;
            }
            m_vReferences.push_back(reference);
        });
}

bool CComponentClipboard::CanApplyTo(const IComponent& target) const
{
    return !IsEmpty() && target.GetTypeName() == m_TypeName && FindScriptName(target) == m_ScriptName;
}

bool CComponentClipboard::ApplyTo(IComponent& target, const CScene& scene) const
{
    if (!CanApplyTo(target))
    {
        return false;
    }
    nlohmann::json previous = nlohmann::json::object();
    target.Serialize(previous);
    try
    {
        target.Deserialize(m_Data);
    }
    catch (const std::exception&)
    {
        target.Deserialize(previous);
        return false;
    }
    target.m_Enabled = m_Enabled;
    size_t referenceIndex = 0;
    target.ForEachEntityReference(
        [this, &scene, &referenceIndex](int& entityIndex)
        {
            entityIndex =
                referenceIndex < m_vReferences.size() ? ResolveReference(m_vReferences[referenceIndex], scene) : -1;
            ++referenceIndex;
        });
    return true;
}

int CComponentClipboard::ResolveReference(const SReference& reference, const CScene& scene)
{
    if (reference.m_EntityIndex < 0)
    {
        return -1;
    }
    const size_t index = static_cast<size_t>(reference.m_EntityIndex);
    if (index < scene.m_vEntities.size() && scene.m_vEntities[index].m_Name == reference.m_EntityName)
    {
        return reference.m_EntityIndex;
    }
    for (size_t entityIndex = 0; entityIndex < scene.m_vEntities.size(); ++entityIndex)
    {
        if (scene.m_vEntities[entityIndex].m_Name == reference.m_EntityName)
        {
            return static_cast<int>(entityIndex);
        }
    }
    return -1;
}
