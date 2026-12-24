#include "editor/editor_component_commands.h"

#include "application_plugin_bridge.h"
#include "editor/editor.h"
#include "editor/editor_component_clipboard.h"
#include "editor/editor_components_ui.h"
#include "engine/scene_runtime.h"
#include "models.h"
#include "scripting/script_component.h"
#include "scripting/script_engine.h"
#include "tex.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace
{
    std::vector<int> CollectTargets(const CScene& scene)
    {
        std::vector<int> vTargets = { scene.m_Selected };
        for (int entityIndex : scene.m_vSelectedEntities)
        {
            if (std::find(vTargets.begin(), vTargets.end(), entityIndex) == vTargets.end())
            {
                vTargets.push_back(entityIndex);
            }
        }
        vTargets.erase(std::remove_if(vTargets.begin(), vTargets.end(),
                                      [&scene](int entityIndex)
                                      {
                                          return entityIndex < 0 ||
                                              entityIndex >= static_cast<int>(scene.m_vEntities.size());
                                      }),
                       vTargets.end());
        return vTargets;
    }

    std::shared_ptr<IComponent> FindByTypeName(CEntity& entity, const std::string& typeName)
    {
        if (const CComponentManager* pComponents = entity.GetComponents())
        {
            for (const std::shared_ptr<IComponent>& pComponent : pComponents->GetAllComponents())
            {
                if (pComponent && pComponent->GetTypeName() == typeName)
                {
                    return pComponent;
                }
            }
        }
        return nullptr;
    }

    std::shared_ptr<IComponent> CreateDefault(const CEditor& editor, CEntity& entity, const IComponent& component)
    {
        std::shared_ptr<IComponent> pDefault = editor.m_ComponentFactories.Create(component.GetTypeName());
        if (!pDefault || pDefault->GetType() != component.GetType())
        {
            return nullptr;
        }
        if (component.GetType() == COMPONENT_SCRIPT)
        {
            const auto& current = static_cast<const CScriptComponent&>(component);
            auto& script = static_cast<CScriptComponent&>(*pDefault);
            script.m_ScriptName = current.m_ScriptName;
            script.m_ScriptPath = current.m_ScriptPath;
            std::string headerPath = quark::script::CScriptEngine::Get().FindScriptHeaderPath(current.m_ScriptName);
            if (headerPath.empty())
            {
                headerPath = current.m_ScriptPath;
            }
            quark::script::SParsedScriptInfo info;
            if (!quark::script::CScriptHeaderParser::ParseHeader(headerPath, info))
            {
                return nullptr;
            }
            script.SyncWithHeaderFields(info.m_vFields);
        }
        CComponentUIHelper::PrepareAddedUiComponent(entity, *pDefault);
        pDefault->m_Enabled = component.m_Enabled;
        return pDefault;
    }

    void ApplyClipboard(CEditor& editor, const CComponentClipboard& clipboard, int entityIndex, IComponent& target)
    {
        if (clipboard.ApplyTo(target, editor.m_Scene))
        {
            CComponentCommands::RefreshRuntime(editor, entityIndex, target);
        }
    }

    void ResetComponent(CEditor& editor, int entityIndex, IComponent& target)
    {
        CEntity& entity = editor.m_Scene.m_vEntities[static_cast<size_t>(entityIndex)];
        if (const std::shared_ptr<IComponent> pDefault = CreateDefault(editor, entity, target))
        {
            CComponentClipboard defaults;
            defaults.Copy(*pDefault, editor.m_Scene);
            ApplyClipboard(editor, defaults, entityIndex, target);
        }
    }

    void PasteAsNew(CEditor& editor, const CComponentClipboard& clipboard, int entityIndex)
    {
        CEntity& entity = editor.m_Scene.m_vEntities[static_cast<size_t>(entityIndex)];
        if (!CComponentUIHelper::AddComponentByType(editor, entity, clipboard.GetTypeName(), clipboard.GetScriptName()))
        {
            return;
        }
        if (const std::shared_ptr<IComponent> pAdded = FindByTypeName(entity, clipboard.GetTypeName()))
        {
            ApplyClipboard(editor, clipboard, entityIndex, *pAdded);
        }
    }
} // anonymous

bool CComponentCommands::CanReset(const IComponent& component)
{
    if (component.GetType() == COMPONENT_SCRIPT)
    {
        return !static_cast<const CScriptComponent&>(component).m_ScriptName.empty();
    }
    return component.GetType() != COMPONENT_MESH;
}

void CComponentCommands::Copy(CEditor& editor, const IComponent& component)
{
    editor.m_Ui.m_Inspector.m_ComponentClipboard.Copy(component, editor.m_Scene);
}

bool CComponentCommands::CanPasteValues(const CEditor& editor, const IComponent& component)
{
    return editor.m_Ui.m_Inspector.m_ComponentClipboard.CanApplyTo(component);
}

bool CComponentCommands::CanPasteAsNew(CEditor& editor, CEntity& entity)
{
    const CComponentClipboard& clipboard = editor.m_Ui.m_Inspector.m_ComponentClipboard;
    return !clipboard.IsEmpty() &&
        CComponentUIHelper::CanAddComponentByType(editor, entity, clipboard.GetTypeName(), clipboard.GetScriptName());
}

void CComponentCommands::Request(CEditor& editor, EComponentCommand command, size_t componentIndex)
{
    SInspectorUiState& inspector = editor.m_Ui.m_Inspector;
    inspector.m_RequestedCommand = command;
    inspector.m_RequestedComponent = componentIndex;
}

void CComponentCommands::ExecuteRequested(CEditor& editor)
{
    SInspectorUiState& inspector = editor.m_Ui.m_Inspector;
    const EComponentCommand command = inspector.m_RequestedCommand;
    inspector.m_RequestedCommand = EComponentCommand::NONE;
    const std::vector<int> vTargets = CollectTargets(editor.m_Scene);
    if (command == EComponentCommand::NONE || vTargets.empty())
    {
        return;
    }
    const CComponentClipboard& clipboard = inspector.m_ComponentClipboard;
    CEntity& primary = editor.m_Scene.m_vEntities[static_cast<size_t>(vTargets.front())];
    const std::shared_ptr<IComponent> pSource =
        primary.GetComponents() ? primary.GetComponents()->GetComponent(inspector.m_RequestedComponent) : nullptr;
    if (!pSource)
    {
        return;
    }
    const std::string typeName = pSource->GetTypeName();
    editor.SaveState();
    for (int entityIndex : vTargets)
    {
        if (command == EComponentCommand::PASTE_AS_NEW)
        {
            PasteAsNew(editor, clipboard, entityIndex);
            continue;
        }
        const std::shared_ptr<IComponent> pTarget =
            FindByTypeName(editor.m_Scene.m_vEntities[static_cast<size_t>(entityIndex)], typeName);
        if (!pTarget)
        {
            continue;
        }
        if (command == EComponentCommand::RESET)
        {
            ResetComponent(editor, entityIndex, *pTarget);
        }
        else
        {
            ApplyClipboard(editor, clipboard, entityIndex, *pTarget);
        }
    }
    editor.m_SceneDirty = true;
    editor.RequestSceneRedraw();
}

void CComponentCommands::RefreshRuntime(CEditor& editor, int entityIndex, IComponent& component)
{
    CEntity& entity = editor.m_Scene.m_vEntities[static_cast<size_t>(entityIndex)];
    switch (component.GetType())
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
        case COMPONENT_CUSTOM:
            if (dynamic_cast<CText3DComponent*>(&component))
            {
                CModelService::UpdateModel(&entity, editor.m_Text);
                CEntityTextureService::MarkEntityBoundsDirty(&entity);
            }
            break;
        case COMPONENT_SCRIPT:
            if (editor.m_IsPlaying)
            {
                quark::script::CScriptEngine::Get().ApplyScriptFields(static_cast<CScriptComponent&>(component));
            }
            break;
        default:
            break;
    }
}
