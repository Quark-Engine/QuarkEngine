#include "scripting/script_entity_wrappers.h"

#include "component.h"
#include "entity.h"
#include "QuarkEngine/SDK.h"
#include "scene.h"
#include "scripting/script_component.h"

#include <cstddef>
#include <memory>
#include <unordered_map>
#include <utility>

namespace quark::script
{
    CScriptEntity* CScriptEntityWrappers::Acquire(CEntity& entity)
    {
        CTransformComponent* pTransform = entity.GetTransformComponent();
        Vec3* pPos = pTransform ? &pTransform->m_Position : nullptr;
        Vec3* pRot = pTransform ? &pTransform->m_Rotation : nullptr;
        Vec3* pScale = pTransform ? &pTransform->m_Scale : nullptr;
        bool* pHasOverride = pTransform ? &pTransform->m_HasLocalMatrixOverride : nullptr;

        CScriptComponent* pScriptComp = entity.GetScriptComponent();
        if (pScriptComp && pScriptComp->m_pScriptEntity)
        {
            pScriptComp->m_pScriptEntity->SetRawEntity(&entity);
            pScriptComp->m_pScriptEntity->SetTransformPointers(pPos, pRot, pScale, pHasOverride);
            return pScriptComp->m_pScriptEntity.get();
        }

        auto& pWrapper = m_Wrappers[entity.m_Id];
        if (!pWrapper)
        {
            pWrapper = std::make_unique<CScriptEntity>(&entity, pPos, pRot, pScale, pHasOverride);
        }
        else
        {
            pWrapper->SetRawEntity(&entity);
            pWrapper->SetTransformPointers(pPos, pRot, pScale, pHasOverride);
        }
        return pWrapper.get();
    }

    void CScriptEntityWrappers::Retire(std::unique_ptr<CScriptEntity>& pWrapper)
    {
        if (!pWrapper)
        {
            return;
        }
        pWrapper->SetRawEntity(nullptr);
        pWrapper->SetTransformPointers(nullptr, nullptr, nullptr, nullptr);
        m_vRetired.push_back(std::move(pWrapper));
    }

    void CScriptEntityWrappers::Reset()
    {
        m_Wrappers.clear();
        m_vRetired.clear();
    }

    void CScriptEntityWrappers::Remap(const std::unordered_map<int, int>& oldIdToNewId)
    {
        std::unordered_map<int, std::unique_ptr<CScriptEntity>> remapped;
        for (auto& pair : m_Wrappers)
        {
            const auto it = oldIdToNewId.find(pair.first);
            if (it != oldIdToNewId.end())
            {
                remapped[it->second] = std::move(pair.second);
            }
            else
            {
                Retire(pair.second);
            }
        }
        m_Wrappers = std::move(remapped);
    }

    void CScriptEntityWrappers::Refresh(CScene& scene)
    {
        for (auto& entity : scene.m_vEntities)
        {
            CScriptComponent* pScriptComp = entity.GetScriptComponent();
            if (pScriptComp && pScriptComp->m_pScriptEntity)
            {
                Bind(*pScriptComp->m_pScriptEntity, entity);
                if (pScriptComp->m_pInstance)
                {
                    pScriptComp->m_pInstance->m_Entity = pScriptComp->m_pScriptEntity.get();
                }
            }
        }
        for (auto it = m_Wrappers.begin(); it != m_Wrappers.end();)
        {
            if (it->first >= 0 && it->first < static_cast<int>(scene.m_vEntities.size()))
            {
                Bind(*it->second, scene.m_vEntities[static_cast<size_t>(it->first)]);
                ++it;
            }
            else
            {
                Retire(it->second);
                it = m_Wrappers.erase(it);
            }
        }
    }

    void CScriptEntityWrappers::Bind(CScriptEntity& wrapper, CEntity& entity)
    {
        CTransformComponent* pTransform = entity.GetTransformComponent();
        Vec3* pPos = pTransform ? &pTransform->m_Position : nullptr;
        Vec3* pRot = pTransform ? &pTransform->m_Rotation : nullptr;
        Vec3* pScale = pTransform ? &pTransform->m_Scale : nullptr;
        bool* pHasOverride = pTransform ? &pTransform->m_HasLocalMatrixOverride : nullptr;
        wrapper.SetRawEntity(&entity);
        wrapper.SetTransformPointers(pPos, pRot, pScale, pHasOverride);
    }
} // quark::script
