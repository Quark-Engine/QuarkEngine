#include "scripting/script_engine.h"

#include "component.h"
#include "engine/entity_resources.h"
#include "entity.h"
#include "QuarkEngine/SDK.h"
#include "scene.h"
#include "scripting/script_call_guard.h"
#include "scripting/script_component.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace quark::script
{
    namespace
    {
        std::vector<int> CollectEntitySubtree(const CScene& scene, const std::vector<int>& vRootIndices)
        {
            const int entityCount = static_cast<int>(scene.m_vEntities.size());
            std::vector<bool> vVisited(scene.m_vEntities.size(), false);
            std::vector<int> vStack = vRootIndices;
            std::vector<int> vResult;
            while (!vStack.empty())
            {
                const int current = vStack.back();
                vStack.pop_back();
                if (current < 0 || current >= entityCount || vVisited[static_cast<size_t>(current)])
                {
                    continue;
                }
                vVisited[static_cast<size_t>(current)] = true;
                vResult.push_back(current);
                const int currentId = scene.m_vEntities[static_cast<size_t>(current)].m_Id;
                for (int childIndex = 0; childIndex < entityCount; ++childIndex)
                {
                    const int parentId = scene.m_vEntities[static_cast<size_t>(childIndex)].m_ParentId;
                    if (parentId >= 0 && (parentId == current || parentId == currentId))
                    {
                        vStack.push_back(childIndex);
                    }
                }
            }
            return vResult;
        }
    } // anonymous

    std::string CScriptEngine::ResolveSceneFilePath(const std::string& scenePath) const
    {
        if (scenePath.empty())
        {
            return "";
        }

        std::error_code ec;
        auto tryCandidate = [&](const fs::path& candidate) -> std::string
        {
            if (fs::is_regular_file(candidate, ec))
            {
                return candidate.string();
            }
            if (!candidate.has_extension())
            {
                fs::path withJson = candidate;
                withJson.replace_extension(".json");
                if (fs::is_regular_file(withJson, ec))
                {
                    return withJson.string();
                }
            }
            return "";
        };

        if (std::string direct = tryCandidate(fs::path(scenePath)); !direct.empty())
        {
            return direct;
        }

        if (!m_ActiveProjectPath.empty())
        {
            const fs::path projectRoot(m_ActiveProjectPath);
            for (const fs::path& candidate :
                 { projectRoot / scenePath, projectRoot / "resources" / scenePath, projectRoot / "scenes" / scenePath })
            {
                if (std::string found = tryCandidate(candidate); !found.empty())
                {
                    return found;
                }
            }
        }

        for (const fs::path& candidate :
             { fs::current_path() / scenePath, fs::current_path() / "resources" / scenePath })
        {
            if (std::string found = tryCandidate(candidate); !found.empty())
            {
                return found;
            }
        }

        return "";
    }

    void CScriptEngine::UpdateActiveSceneIdentity(const std::string& resolvedScenePath)
    {
        if (resolvedScenePath.empty())
        {
            m_ActiveScenePath.clear();
            m_ActiveSceneName.clear();
            return;
        }

        m_ActiveSceneName = fs::path(resolvedScenePath).stem().string();
        m_ActiveScenePath = MakeSceneDisplayPath(resolvedScenePath);
    }

    std::string CScriptEngine::MakeSceneDisplayPath(const std::string& resolvedScenePath) const
    {
        const fs::path scenePath(resolvedScenePath);
        if (!m_ActiveProjectPath.empty())
        {
            std::error_code ec;
            const fs::path relative = fs::relative(scenePath, fs::path(m_ActiveProjectPath), ec);
            if (!ec && !relative.empty() && relative.string().rfind("..", 0) != 0)
            {
                return relative.generic_string();
            }
        }
        return scenePath.generic_string();
    }

    bool CScriptEngine::RequestLoadScene(const std::string& scenePath)
    {
        return SubmitSceneRequest({ ESceneRequestType::LOAD_SINGLE, scenePath });
    }

    bool CScriptEngine::RequestLoadSceneAdditive(const std::string& scenePath)
    {
        return SubmitSceneRequest({ ESceneRequestType::LOAD_ADDITIVE, scenePath });
    }

    bool CScriptEngine::RequestUnloadScene(const std::string& scenePath)
    {
        const std::string displayPath = MakeSceneDisplayPath(ResolveSceneFilePath(scenePath));
        const bool isLoaded = std::any_of(m_vAdditiveScenes.begin(), m_vAdditiveScenes.end(),
                                          [&displayPath](const SAdditiveScene& loaded)
                                          {
                                              return loaded.m_Path == displayPath;
                                          });
        if (!isLoaded)
        {
            LogMessage(EScriptLogLevel::WARNING,
                       "SceneManager::UnloadScene: '" + scenePath + "' is not an additively loaded scene");
            return false;
        }
        return SubmitSceneRequest({ ESceneRequestType::UNLOAD, scenePath });
    }

    std::uint64_t CScriptEngine::RequestLoadSceneAsync(const std::string& scenePath, ESceneLoadMode mode)
    {
        const std::string resolved = m_pActiveScene ? ResolveSceneFilePath(scenePath) : "";
        if (resolved.empty())
        {
            LogMessage(EScriptLogLevel::ERR, "SceneManager: scene not found '" + scenePath + "'");
            return 0;
        }
        return m_SceneLoader.Start(resolved, mode, m_pActiveScene->m_pComponentRegistry);
    }

    const char* CScriptEngine::GetLoadedScenePath(int index) const
    {
        if (index == 0 && !m_ActiveScenePath.empty())
        {
            return m_ActiveScenePath.c_str();
        }
        const size_t additiveIndex = static_cast<size_t>(index) - 1;
        return index > 0 && additiveIndex < m_vAdditiveScenes.size() ? m_vAdditiveScenes[additiveIndex].m_Path.c_str()
                                                                     : nullptr;
    }

    bool CScriptEngine::SubmitSceneRequest(SSceneRequest request)
    {
        if (!m_pActiveScene || request.m_Path.empty())
        {
            return false;
        }
        const std::string resolved = ResolveSceneFilePath(request.m_Path);
        if (resolved.empty())
        {
            LogMessage(EScriptLogLevel::ERR, "SceneManager: scene not found '" + request.m_Path + "'");
            return false;
        }
        request.m_Path = resolved;
        return QueueSceneRequest(std::move(request));
    }

    bool CScriptEngine::QueueSceneRequest(SSceneRequest request)
    {
        if (!m_InUpdatePlay && !m_pCurrentScript)
        {
            return ExecuteSceneRequest(*m_pActiveScene, request);
        }
        if (request.m_Type == ESceneRequestType::LOAD_SINGLE || request.m_Type == ESceneRequestType::LOAD_GAME)
        {
            std::erase_if(m_vPendingSceneRequests,
                          [](const SSceneRequest& pending)
                          {
                              return pending.m_Type != ESceneRequestType::SAVE_GAME;
                          });
        }
        m_vPendingSceneRequests.push_back(std::move(request));
        return true;
    }

    bool CScriptEngine::ReloadActiveScene()
    {
        if (m_ActiveScenePath.empty())
        {
            return false;
        }
        return RequestLoadScene(m_ActiveScenePath);
    }

    void CScriptEngine::MarkDontDestroyOnLoad(int entityId)
    {
        if (entityId >= 0)
        {
            m_DontDestroyEntityIds.insert(entityId);
        }
    }

    void CScriptEngine::RequestDestroyEntity(int entityId)
    {
        if (!m_pActiveScene || entityId < 0)
        {
            return;
        }
        CScene& scene = *m_pActiveScene;
        const int entityIndex = scene.FindEntityIndexById(entityId);
        if (entityIndex < 0)
        {
            return;
        }
        if (!m_InUpdatePlay && !m_pCurrentScript)
        {
            DestroyEntitiesNow(scene, { entityId });
            return;
        }
        if (IsEntityPendingDestroy(entityId))
        {
            return;
        }
        m_vPendingDestroyIds.push_back(entityId);
        for (int index : CollectEntitySubtree(scene, { entityIndex }))
        {
            CEntity& entity = scene.m_vEntities[static_cast<size_t>(index)];
            SetEntityComponentsEnabled(entity, false);
            if (CScriptComponent* pScriptComp = entity.GetScriptComponent(); pScriptComp && pScriptComp->m_pInstance)
            {
                m_PendingDestroyScripts.insert(pScriptComp->m_pInstance);
            }
        }
    }

    bool CScriptEngine::IsEntityPendingDestroy(int entityId) const
    {
        return std::find(m_vPendingDestroyIds.begin(), m_vPendingDestroyIds.end(), entityId) !=
            m_vPendingDestroyIds.end();
    }

    void CScriptEngine::FlushPendingDestroys(CScene& scene)
    {
        constexpr int MAX_FLUSH_PASSES = 16;
        for (int pass = 0; pass < MAX_FLUSH_PASSES && !m_vPendingDestroyIds.empty(); ++pass)
        {
            const std::vector<int> vEntityIds = std::move(m_vPendingDestroyIds);
            m_vPendingDestroyIds.clear();
            DestroyEntitiesNow(scene, vEntityIds);
        }
        m_vPendingDestroyIds.clear();
        m_PendingDestroyScripts.clear();
    }

    void CScriptEngine::DestroyEntitiesNow(CScene& scene, const std::vector<int>& vEntityIds)
    {
        std::vector<int> vRootIndices;
        for (int entityId : vEntityIds)
        {
            const int entityIndex = scene.FindEntityIndexById(entityId);
            if (entityIndex >= 0)
            {
                vRootIndices.push_back(entityIndex);
            }
        }
        std::vector<int> vEraseIndices = CollectEntitySubtree(scene, vRootIndices);
        if (vEraseIndices.empty())
        {
            return;
        }
        std::sort(vEraseIndices.begin(), vEraseIndices.end());

        for (int index : vEraseIndices)
        {
            CScriptComponent* pScriptComp = scene.m_vEntities[static_cast<size_t>(index)].GetScriptComponent();
            if (!pScriptComp || !pScriptComp->m_pInstance)
            {
                continue;
            }
            IScript* pInstance = pScriptComp->m_pInstance;
            {
                CScriptCallGuard::Run(pInstance, "OnDestroy",
                                      [&]()
                                      {
                                          pInstance->OnDestroy();
                                      });
            }
            pScriptComp = scene.m_vEntities[static_cast<size_t>(index)].GetScriptComponent();
            if (pScriptComp && pScriptComp->m_pInstance == pInstance)
            {
                DestroyScript(pScriptComp->m_ScriptName, pInstance);
                pScriptComp->m_pInstance = nullptr;
                m_EntityWrappers.Retire(pScriptComp->m_pScriptEntity);
            }
        }

        std::vector<bool> vErase(scene.m_vEntities.size(), false);
        for (int index : vEraseIndices)
        {
            vErase[static_cast<size_t>(index)] = true;
        }

        std::unordered_map<int, int> oldIdToNewId;
        std::vector<int> vNewIndices(scene.m_vEntities.size(), -1);
        std::vector<CEntity> vKept;
        vKept.reserve(scene.m_vEntities.size() - vEraseIndices.size());
        for (size_t index = 0; index < scene.m_vEntities.size(); ++index)
        {
            if (vErase[index])
            {
                quark::ReleaseEntityResources(scene.m_vEntities[index]);
                continue;
            }
            vNewIndices[index] = static_cast<int>(vKept.size());
            oldIdToNewId[scene.m_vEntities[index].m_Id] = vNewIndices[index];
            vKept.push_back(std::move(scene.m_vEntities[index]));
        }
        scene.m_vEntities = std::move(vKept);

        for (size_t index = 0; index < scene.m_vEntities.size(); ++index)
        {
            CEntity& entity = scene.m_vEntities[index];
            entity.m_Id = static_cast<int>(index);
            if (entity.m_ParentId >= 0)
            {
                const auto it = oldIdToNewId.find(entity.m_ParentId);
                entity.m_ParentId = it != oldIdToNewId.end() ? it->second : -1;
            }
        }

        RemapEntityIds(scene.m_vEntities, oldIdToNewId);

        std::unordered_set<int> remappedDontDestroy;
        for (int entityId : m_DontDestroyEntityIds)
        {
            const auto it = oldIdToNewId.find(entityId);
            if (it != oldIdToNewId.end())
            {
                remappedDontDestroy.insert(it->second);
            }
        }
        m_DontDestroyEntityIds = std::move(remappedDontDestroy);

        std::vector<int> vRemappedPending;
        for (int entityId : m_vPendingDestroyIds)
        {
            const auto it = oldIdToNewId.find(entityId);
            if (it != oldIdToNewId.end())
            {
                vRemappedPending.push_back(it->second);
            }
        }
        m_vPendingDestroyIds = std::move(vRemappedPending);

        m_PhysicsWorld.RemapEntityIds(oldIdToNewId);
        m_PhysicsWorld2D.RemapEntityIds(oldIdToNewId);
        m_EntityWrappers.Remap(oldIdToNewId);
        m_UiClicks.RemapEntities(oldIdToNewId);
        m_EntityWrappers.Refresh(scene);
        scene.RemapSelection(vNewIndices);
        scene.BumpTransformRevision();
    }

    void CScriptEngine::FlushPendingSceneLoad(CScene& scene)
    {
        constexpr float PREPARE_SECONDS_PER_FRAME = 0.004f;
        const std::vector<SSceneRequest> vRequests = std::move(m_vPendingSceneRequests);
        m_vPendingSceneRequests.clear();
        for (const SSceneRequest& request : vRequests)
        {
            ExecuteSceneRequest(scene, request);
        }
        for (const std::string& error : m_SceneLoader.Update(m_RestoreEntity, PREPARE_SECONDS_PER_FRAME))
        {
            LogMessage(EScriptLogLevel::ERR, error);
        }
        while (std::optional<CScriptSceneLoader::SLoadedScene> loaded = m_SceneLoader.TakeReady())
        {
            if (loaded->m_Mode == ESceneLoadMode::SINGLE)
            {
                ReplaceScene(scene, loaded->m_Scene, loaded->m_Path);
            }
            else
            {
                AppendScene(scene, loaded->m_Scene, loaded->m_Path);
            }
        }
    }

    bool CScriptEngine::ExecuteSceneRequest(CScene& scene, const SSceneRequest& request)
    {
        if (request.m_Type == ESceneRequestType::UNLOAD)
        {
            return UnloadAdditiveScene(scene, MakeSceneDisplayPath(request.m_Path));
        }
        if (request.m_Type == ESceneRequestType::SAVE_GAME)
        {
            return SaveGameNow(scene, request);
        }
        if (request.m_Type == ESceneRequestType::LOAD_GAME)
        {
            return LoadGameNow(scene, request.m_Path);
        }
        CScene loadedScene;
        loadedScene.m_pComponentRegistry = scene.m_pComponentRegistry;
        std::string error;
        if (!CScriptSceneLoader::Load(request.m_Path, m_RestoreEntity, loadedScene, error))
        {
            LogMessage(EScriptLogLevel::ERR, "Cannot load the scene '" + request.m_Path + "': " + error);
            return false;
        }
        if (request.m_Type == ESceneRequestType::LOAD_ADDITIVE)
        {
            AppendScene(scene, loadedScene, request.m_Path);
        }
        else
        {
            ReplaceScene(scene, loadedScene, request.m_Path);
        }
        return true;
    }

    void CScriptEngine::RemapEntityIds(std::vector<CEntity>& vEntities,
                                       const std::unordered_map<int, int>& oldIdToNewId)
    {
        for (CEntity& entity : vEntities)
        {
            entity.m_pComponents->ForEachEntityReference(
                [&oldIdToNewId](int& entityId)
                {
                    const auto iterator = oldIdToNewId.find(entityId);
                    entityId = iterator != oldIdToNewId.end() ? iterator->second : -1;
                });
        }
    }

    void CScriptEngine::AppendScene(CScene& scene, CScene& loadedScene, const std::string& resolvedScenePath)
    {
        FlushPendingDestroys(scene);
        const int sceneId = m_NextAdditiveSceneId++;
        const int baseIndex = static_cast<int>(scene.m_vEntities.size());
        const int entityCount = static_cast<int>(loadedScene.m_vEntities.size());
        const auto remap = [baseIndex, entityCount](int& entityId)
        {
            entityId = entityId >= 0 && entityId < entityCount ? baseIndex + entityId : -1;
        };
        scene.m_vEntities.reserve(scene.m_vEntities.size() + loadedScene.m_vEntities.size());
        for (CEntity& entity : loadedScene.m_vEntities)
        {
            remap(entity.m_Id);
            remap(entity.m_ParentId);
            entity.m_pComponents->ForEachEntityReference(remap);
            entity.m_LoadedSceneId = sceneId;
            scene.m_vEntities.push_back(std::move(entity));
        }
        loadedScene.m_vEntities.clear();
        m_vAdditiveScenes.push_back({ sceneId, MakeSceneDisplayPath(resolvedScenePath) });
        scene.MarkHierarchyDirty();
        m_EntityWrappers.Refresh(scene);
        StartEntityScripts(scene, static_cast<size_t>(baseIndex), static_cast<size_t>(baseIndex + entityCount));
        FlushPendingDestroys(scene);
        scene.BumpTransformRevision();
        LogMessage(EScriptLogLevel::INFO, "Added scene: " + MakeSceneDisplayPath(resolvedScenePath));
    }

    bool CScriptEngine::UnloadAdditiveScene(CScene& scene, const std::string& displayPath)
    {
        const auto iterator = std::find_if(m_vAdditiveScenes.begin(), m_vAdditiveScenes.end(),
                                           [&displayPath](const SAdditiveScene& loaded)
                                           {
                                               return loaded.m_Path == displayPath;
                                           });
        if (iterator == m_vAdditiveScenes.end())
        {
            return false;
        }
        const int sceneId = iterator->m_Id;
        m_vAdditiveScenes.erase(iterator);
        FlushPendingDestroys(scene);

        std::vector<int> vPersistentRoots;
        for (int entityId : m_DontDestroyEntityIds)
        {
            vPersistentRoots.push_back(scene.FindEntityIndexById(entityId));
        }
        for (int index : CollectEntitySubtree(scene, vPersistentRoots))
        {
            scene.m_vEntities[static_cast<size_t>(index)].m_LoadedSceneId = 0;
        }
        for (int index : vPersistentRoots)
        {
            if (index < 0)
            {
                continue;
            }
            CEntity& entity = scene.m_vEntities[static_cast<size_t>(index)];
            const int parentIndex = scene.FindEntityIndexById(entity.m_ParentId);
            if (parentIndex >= 0 && scene.m_vEntities[static_cast<size_t>(parentIndex)].m_LoadedSceneId == sceneId)
            {
                entity.m_ParentId = -1;
            }
        }
        std::vector<int> vDestroyedIds;
        for (const CEntity& entity : scene.m_vEntities)
        {
            if (entity.m_LoadedSceneId == sceneId)
            {
                vDestroyedIds.push_back(entity.m_Id);
            }
        }
        scene.MarkHierarchyDirty();
        DestroyEntitiesNow(scene, vDestroyedIds);
        FlushPendingDestroys(scene);
        LogMessage(EScriptLogLevel::INFO, "Unloaded scene: " + displayPath);
        return true;
    }

    void CScriptEngine::ReplaceScene(CScene& scene, CScene& loadedScene, const std::string& resolvedScenePath)
    {
        FlushPendingDestroys(scene);

        std::unordered_set<int> survivingIndices;
        std::vector<int> vQueue;
        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            if (m_DontDestroyEntityIds.count(scene.m_vEntities[i].m_Id) > 0)
            {
                const int idx = static_cast<int>(i);
                if (survivingIndices.insert(idx).second)
                {
                    vQueue.push_back(idx);
                }
            }
        }
        for (size_t q = 0; q < vQueue.size(); ++q)
        {
            const int parentIdx = vQueue[q];
            const int parentId = scene.m_vEntities[static_cast<size_t>(parentIdx)].m_Id;
            for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
            {
                const int childIdx = static_cast<int>(i);
                if (scene.m_vEntities[i].m_ParentId == parentIdx || scene.m_vEntities[i].m_ParentId == parentId)
                {
                    if (survivingIndices.insert(childIdx).second)
                    {
                        vQueue.push_back(childIdx);
                    }
                }
            }
        }

        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            if (survivingIndices.count(static_cast<int>(i)) > 0)
            {
                continue;
            }
            if (CScriptComponent* pScriptComp = scene.m_vEntities[i].GetScriptComponent())
            {
                if (pScriptComp->m_pInstance)
                {
                    CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnDestroy",
                                          [&]()
                                          {
                                              pScriptComp->m_pInstance->OnDestroy();
                                          });
                    DestroyScript(pScriptComp->m_ScriptName, pScriptComp->m_pInstance);
                    pScriptComp->m_pInstance = nullptr;
                    m_EntityWrappers.Retire(pScriptComp->m_pScriptEntity);
                }
            }
        }

        std::vector<CEntity> vSurvivingEntities;
        std::vector<int> vSurvivingOldIndices;
        std::vector<int> vSurvivingOldIds;
        std::vector<int> vSurvivingOldParents;
        vSurvivingEntities.reserve(survivingIndices.size());

        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            if (survivingIndices.count(static_cast<int>(i)) > 0)
            {
                vSurvivingOldIndices.push_back(static_cast<int>(i));
                vSurvivingOldIds.push_back(scene.m_vEntities[i].m_Id);
                vSurvivingOldParents.push_back(scene.m_vEntities[i].m_ParentId);
                vSurvivingEntities.push_back(std::move(scene.m_vEntities[i]));
                continue;
            }
            quark::ReleaseEntityResources(scene.m_vEntities[i]);
        }

        m_vAdditiveScenes.clear();
        const size_t newSceneEntityCount = loadedScene.m_vEntities.size();
        scene.m_vEntities = std::move(loadedScene.m_vEntities);
        scene.m_Fog = loadedScene.m_Fog;
        scene.m_Selected = -1;
        scene.m_vSelectedEntities.clear();
        m_PhysicsWorld.Reset();
        m_PhysicsWorld2D.Reset();

        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            scene.m_vEntities[i].m_Id = static_cast<int>(i);
            if (CRigidbodyComponent* pBody = scene.m_vEntities[i].GetRigidbodyComponent())
            {
                pBody->ResetRuntimeState();
            }
            if (CRigidbody2DComponent* pBody = scene.m_vEntities[i].Get<CRigidbody2DComponent>())
            {
                pBody->ResetRuntimeState();
            }
        }

        if (m_OnSceneLoaded)
        {
            m_OnSceneLoaded(scene);
        }

        std::unordered_map<int, int> oldIndexToNewIndex;
        std::unordered_set<int> newDontDestroyIds;
        for (size_t k = 0; k < vSurvivingEntities.size(); ++k)
        {
            const int newIdx = static_cast<int>(newSceneEntityCount + k);
            oldIndexToNewIndex[vSurvivingOldIndices[k]] = newIdx;
            if (m_DontDestroyEntityIds.count(vSurvivingOldIds[k]) > 0)
            {
                newDontDestroyIds.insert(newIdx);
            }
            vSurvivingEntities[k].m_Id = newIdx;
            vSurvivingEntities[k].m_LoadedSceneId = 0;
            if (CLightComponent* pLight = vSurvivingEntities[k].GetLightComponent())
            {
                pLight->ResetRuntimeState();
            }
            if (CRigidbodyComponent* pBody = vSurvivingEntities[k].GetRigidbodyComponent())
            {
                pBody->ResetRuntimeState();
            }
            if (CRigidbody2DComponent* pBody = vSurvivingEntities[k].Get<CRigidbody2DComponent>())
            {
                pBody->ResetRuntimeState();
            }
        }

        std::unordered_map<int, int> oldIdToNewId;
        for (size_t k = 0; k < vSurvivingEntities.size(); ++k)
        {
            const auto parent = oldIndexToNewIndex.find(vSurvivingOldParents[k]);
            vSurvivingEntities[k].m_ParentId = parent != oldIndexToNewIndex.end() ? parent->second : -1;
            oldIdToNewId[vSurvivingOldIds[k]] = vSurvivingEntities[k].m_Id;
        }
        m_DontDestroyEntityIds = std::move(newDontDestroyIds);
        RemapEntityIds(vSurvivingEntities, oldIdToNewId);
        std::move(vSurvivingEntities.begin(), vSurvivingEntities.end(), std::back_inserter(scene.m_vEntities));
        m_EntityWrappers.Remap(oldIdToNewId);
        m_UiClicks.RemapEntities(oldIdToNewId);
        m_EntityWrappers.Refresh(scene);

        UpdateActiveSceneIdentity(resolvedScenePath);
        if (m_pLoadingGame)
        {
            RestoreGameState(scene);
        }
        StartEntityScripts(scene, 0, newSceneEntityCount);
        if (m_pLoadingGame)
        {
            RestoreGameScripts(scene);
        }
        m_FixedAccumulator = 0.0f;
        FlushPendingDestroys(scene);
        scene.BumpTransformRevision();
        LogMessage(EScriptLogLevel::INFO, "Loaded scene: " + m_ActiveScenePath);
    }
} // quark::script
