#include "scripting/script_callbacks.h"

#include "component.h"
#include "engine/component_factory_registry.h"
#include "engine/scene_document.h"
#include "engine/scene_files.h"
#include "engine/transform.h"
#include "entity.h"
#include "models.h"
#include "QuarkEngine/SDK.h"
#include "scene.h"
#include "scripting/script_callback_utils.h"
#include "scripting/script_component.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace quark::script
{
    namespace
    {
        std::string MakeUniqueEntityNameInScene(const CScene& scene, const std::string& baseName)
        {
            auto isNameTaken = [&scene](const std::string& candidate)
            {
                for (const auto& entity : scene.m_vEntities)
                {
                    if (entity.m_Name == candidate)
                    {
                        return true;
                    }
                }
                return false;
            };
            if (!isNameTaken(baseName))
            {
                return baseName;
            }
            for (int suffix = 1;; ++suffix)
            {
                const std::string candidate = baseName + " (" + std::to_string(suffix) + ")";
                if (!isNameTaken(candidate))
                {
                    return candidate;
                }
            }
        }

        void EnsureRuntimeEntityModel(CEntity& entity)
        {
            CMeshComponent* pMesh = entity.GetMeshComponent();
            if (!pMesh || (pMesh->m_Model.meshCount > 0 && pMesh->m_Model.meshes != nullptr))
            {
                return;
            }

            if (pMesh->m_pAsset && pMesh->m_pAsset->m_IsProcedural && pMesh->m_pAsset->pfnGenerator)
            {
                if (::IsWindowReady())
                {
                    CSharedModelCache::Acquire(*pMesh->m_pAsset, std::max(3, pMesh->m_Segments), pMesh->m_Model);
                    pMesh->m_OwnsModelInstance = true;
                    pMesh->m_BoundsDirty = true;
                    pMesh->m_ShaderAssigned = false;
                }
                return;
            }

            if (!::IsWindowReady())
            {
                return;
            }

            const int seg = std::clamp(pMesh->m_Segments, 3, 64);
            switch (pMesh->m_Type)
            {
                case OBJECT_SPHERE:
                    pMesh->m_Model = ::LoadModelFromMesh(::GenMeshSphere(1.0f, seg, seg));
                    pMesh->m_OwnsModelInstance = true;
                    break;
                case OBJECT_CONE:
                    pMesh->m_Model = ::LoadModelFromMesh(::GenMeshCone(1.0f, 1.0f, seg));
                    pMesh->m_OwnsModelInstance = true;
                    break;
                case OBJECT_CYLINDER:
                    pMesh->m_Model = ::LoadModelFromMesh(::GenMeshCylinder(1.0f, 1.0f, seg));
                    pMesh->m_OwnsModelInstance = true;
                    break;
                case OBJECT_TORUS:
                    pMesh->m_Model = ::LoadModelFromMesh(::GenMeshTorus(1.0f, 1.0f, seg, seg));
                    pMesh->m_OwnsModelInstance = true;
                    break;
                case OBJECT_HEMISPHERE:
                    pMesh->m_Model = ::LoadModelFromMesh(::GenMeshHemiSphere(1.0f, seg, seg));
                    pMesh->m_OwnsModelInstance = true;
                    break;
                case OBJECT_CUBE:
                case OBJECT_CAPSULE:
                default:
                    pMesh->m_Model = ::LoadModelFromMesh(::GenMeshCube(1.0f, 1.0f, 1.0f));
                    pMesh->m_OwnsModelInstance = true;
                    break;
            }
            pMesh->m_BoundsDirty = true;
            pMesh->m_ShaderAssigned = false;
        }

        fs::path ResolvePrefabPath(const std::string& prefabPath)
        {
            fs::path requested(prefabPath);
            if (!requested.has_extension())
            {
                requested.replace_extension(".prefab");
            }
            std::vector<fs::path> vCandidates = { requested };
            const std::string& projectPath = CScriptEngine::Get().GetActiveProjectPath();
            if (!projectPath.empty() && requested.is_relative())
            {
                vCandidates.push_back(fs::path(projectPath) / requested);
                vCandidates.push_back(fs::path(projectPath) / "resources" / requested);
            }
            if (requested.is_relative())
            {
                vCandidates.push_back(fs::current_path() / "resources" / requested);
            }
            std::error_code ec;
            for (const fs::path& candidate : vCandidates)
            {
                if (fs::is_regular_file(candidate, ec))
                {
                    return candidate;
                }
            }
            return requested;
        }
    } // anonymous

    void RegisterSceneCallbacks()
    {
        g_SceneCallbacks.pfnFindEntityByName = [](const char* pName) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pName)
            {
                return nullptr;
            }
            for (auto& entity : pScene->m_vEntities)
            {
                if (entity.m_Name == pName && !CScriptEngine::Get().IsEntityPendingDestroy(entity.m_Id))
                {
                    return AcquireScriptEntity(entity);
                }
            }
            return nullptr;
        };

        g_SceneCallbacks.pfnFindEntityById = [](int entityId) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || entityId < 0 || CScriptEngine::Get().IsEntityPendingDestroy(entityId))
            {
                return nullptr;
            }
            for (auto& entity : pScene->m_vEntities)
            {
                if (entity.m_Id == entityId)
                {
                    return AcquireScriptEntity(entity);
                }
            }
            if (entityId < static_cast<int>(pScene->m_vEntities.size()))
            {
                return AcquireScriptEntity(pScene->m_vEntities[entityId]);
            }
            return nullptr;
        };

        g_SceneCallbacks.pfnFindEntitiesWithTag = [](const char* pTag, CScriptEntity** ppOutEntities,
                                                     int maxCount) -> int
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pTag || pTag[0] == '\0')
            {
                return 0;
            }
            int foundCount = 0;
            for (auto& entity : pScene->m_vEntities)
            {
                const bool hasTag =
                    std::find(entity.m_vTags.begin(), entity.m_vTags.end(), pTag) != entity.m_vTags.end();
                if (!hasTag || CScriptEngine::Get().IsEntityPendingDestroy(entity.m_Id))
                {
                    continue;
                }
                if (ppOutEntities && foundCount < maxCount)
                {
                    ppOutEntities[foundCount] = AcquireScriptEntity(entity);
                }
                ++foundCount;
            }
            return foundCount;
        };

        g_SceneCallbacks.pfnInstantiateEntity = [](CScriptEntity* pSourceEntity) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pSourceEntity || !pSourceEntity->GetRawEntity())
            {
                return nullptr;
            }
            const int sourceId = pSourceEntity->GetId();
            int sourceIndex = -1;
            for (int i = 0; i < static_cast<int>(pScene->m_vEntities.size()); ++i)
            {
                if (pScene->m_vEntities[i].m_Id == sourceId || &pScene->m_vEntities[i] == pSourceEntity->GetRawEntity())
                {
                    sourceIndex = i;
                    break;
                }
            }
            if (sourceIndex < 0)
            {
                return nullptr;
            }

            CEntity cloned = pScene->m_vEntities[sourceIndex];
            cloned.m_Id = static_cast<int>(pScene->m_vEntities.size());
            auto isNameTaken = [pScene](const std::string& candidate)
            {
                for (const auto& entity : pScene->m_vEntities)
                {
                    if (entity.m_Name == candidate)
                    {
                        return true;
                    }
                }
                return false;
            };
            std::string uniqueName = cloned.m_Name;
            for (int suffix = 1; isNameTaken(uniqueName); ++suffix)
            {
                uniqueName = cloned.m_Name + " (" + std::to_string(suffix) + ")";
            }
            cloned.m_Name = uniqueName;
            pScene->m_vEntities.push_back(std::move(cloned));
            CScriptEngine::Get().GetEntityWrappers().Refresh(*pScene);

            CEntity& spawned = pScene->m_vEntities.back();
            EnsureRuntimeEntityModel(spawned);
            if (CScriptEngine::Get().CreateEntityScript(spawned))
            {
                CScriptEngine::Get().StartEntityScript(spawned);
            }
            return AcquireScriptEntity(spawned);
        };

        g_SceneCallbacks.pfnInstantiatePrefab = [](const char* pPrefabPath) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pPrefabPath || pPrefabPath[0] == '\0')
            {
                return nullptr;
            }

            const fs::path resolvedPath = ResolvePrefabPath(pPrefabPath);
            std::ifstream prefabFile(resolvedPath);
            if (!prefabFile.is_open())
            {
                CScriptEngine::Get().LogMessage(
                    EScriptLogLevel::ERR, "Scene::Instantiate: prefab not found '" + std::string(pPrefabPath) + "'");
                return nullptr;
            }
            std::stringstream buffer;
            buffer << prefabFile.rdbuf();

            CComponentFactoryRegistry defaultFactories;
            const CComponentFactoryRegistry* pFactories =
                pScene->m_pComponentRegistry ? pScene->m_pComponentRegistry : &defaultFactories;
            std::vector<int> vCreatedIndices;
            if (!quark::CSceneDocument::InstantiatePrefab(buffer.str(), *pScene, *pFactories, -1, &vCreatedIndices) ||
                vCreatedIndices.empty())
            {
                return nullptr;
            }

            CScriptEngine::Get().GetEntityWrappers().Refresh(*pScene);
            for (int createdIdx : vCreatedIndices)
            {
                if (createdIdx < 0 || createdIdx >= static_cast<int>(pScene->m_vEntities.size()))
                {
                    continue;
                }
                CEntity& spawned = pScene->m_vEntities[createdIdx];
                EnsureRuntimeEntityModel(spawned);
                if (CScriptEngine::Get().CreateEntityScript(spawned))
                {
                    CScriptEngine::Get().StartEntityScript(spawned);
                }
            }

            return AcquireScriptEntity(pScene->m_vEntities[vCreatedIndices.front()]);
        };

        g_SceneCallbacks.pfnCreateEntity = [](const char* pName, Vec3 position) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene)
            {
                return nullptr;
            }

            const int newId = static_cast<int>(pScene->m_vEntities.size());
            CEntity entity(newId);
            const std::string baseName = (pName && pName[0] != '\0') ? pName : "Entity";
            entity.m_Name = MakeUniqueEntityNameInScene(*pScene, baseName);
            if (CTransformComponent* pTransform = entity.GetTransformComponent())
            {
                pTransform->m_Position = position;
                pTransform->ClearLocalMatrixOverride();
            }
            if (CMeshComponent* pMesh = entity.GetMeshComponent())
            {
                pMesh->m_Enabled = false;
            }
            pScene->m_vEntities.push_back(std::move(entity));
            CScriptEngine::Get().GetEntityWrappers().Refresh(*pScene);
            pScene->BumpTransformRevision();
            return AcquireScriptEntity(pScene->m_vEntities.back());
        };

        g_SceneCallbacks.pfnCreatePrimitive = [](int primitiveType, const char* pName, Vec3 position,
                                                 Vec3 scale) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene)
            {
                return nullptr;
            }

            const int newId = static_cast<int>(pScene->m_vEntities.size());
            CEntity entity(newId);
            const EObjectType objType = static_cast<EObjectType>(std::clamp(primitiveType, 0, 6));
            const std::string defaultName = ObjectTypeName(objType);
            const std::string baseName = (pName && pName[0] != '\0') ? pName : defaultName;
            entity.m_Name = MakeUniqueEntityNameInScene(*pScene, baseName);

            if (CTransformComponent* pTransform = entity.GetTransformComponent())
            {
                pTransform->m_Position = position;
                pTransform->m_Scale = scale;
                pTransform->ClearLocalMatrixOverride();
            }
            if (CMeshComponent* pMesh = entity.GetMeshComponent())
            {
                pMesh->m_Enabled = true;
                pMesh->m_Type = objType;
                pMesh->m_AssetName = defaultName;
                pMesh->m_Segments = 16;
                for (const auto& existing : pScene->m_vEntities)
                {
                    if (const CMeshComponent* pExistingMesh = existing.GetMeshComponent())
                    {
                        if (pExistingMesh->m_pAsset && pExistingMesh->m_AssetName == defaultName)
                        {
                            pMesh->m_pAsset = pExistingMesh->m_pAsset;
                            break;
                        }
                    }
                }
            }

            if (!entity.GetMaterialComponent())
            {
                entity.GetComponents()->AddComponent(std::make_shared<CMaterialComponent>());
            }

            auto pCollider = std::make_shared<CCollisionComponent>();
            if (objType == OBJECT_SPHERE)
            {
                pCollider->m_ColliderType = COLLIDER_SPHERE;
                pCollider->m_Radius = 0.5f;
            }
            else if (objType == OBJECT_CAPSULE)
            {
                pCollider->m_ColliderType = COLLIDER_CAPSULE;
                pCollider->m_Radius = 0.5f;
                pCollider->m_Height = 2.0f;
            }
            else
            {
                pCollider->m_ColliderType = COLLIDER_BOX;
                pCollider->m_Size = { 1.0f, 1.0f, 1.0f };
            }
            entity.GetComponents()->AddComponent(pCollider);

            EnsureRuntimeEntityModel(entity);
            pScene->m_vEntities.push_back(std::move(entity));
            CScriptEngine::Get().GetEntityWrappers().Refresh(*pScene);
            pScene->BumpTransformRevision();
            return AcquireScriptEntity(pScene->m_vEntities.back());
        };

        g_SceneCallbacks.pfnDestroyEntity = [](CScriptEntity* pEntity)
        {
            if (pEntity)
            {
                g_SceneCallbacks.pfnDestroyEntityById(pEntity->GetId());
            }
        };

        g_SceneCallbacks.pfnDestroyEntityById = [](int entityId)
        {
            CScriptEngine::Get().RequestDestroyEntity(entityId);
        };

        g_SceneCallbacks.pfnLoadScene = [](const char* pScenePath) -> bool
        {
            if (!pScenePath || pScenePath[0] == '\0')
            {
                return false;
            }
            return CScriptEngine::Get().RequestLoadScene(pScenePath);
        };

        g_SceneCallbacks.pfnReloadScene = []() -> bool
        {
            return CScriptEngine::Get().ReloadActiveScene();
        };

        g_SceneCallbacks.pfnGetActiveSceneName = []() -> const char*
        {
            return CScriptEngine::Get().GetActiveSceneName().c_str();
        };

        g_SceneCallbacks.pfnGetActiveScenePath = []() -> const char*
        {
            return CScriptEngine::Get().GetActiveScenePath().c_str();
        };

        g_SceneCallbacks.pfnGetSceneCount = []() -> int
        {
            const std::string& projectPath = CScriptEngine::Get().GetActiveProjectPath();
            if (projectPath.empty())
            {
                return 0;
            }
            std::error_code ec;
            return static_cast<int>(
                quark::CSceneFiles::Find(projectPath, quark::ESceneSearch::PROJECT_AND_RESOURCES, ec).size());
        };

        g_SceneCallbacks.pfnGetScenePath = [](int index) -> const char*
        {
            const std::string& projectPath = CScriptEngine::Get().GetActiveProjectPath();
            if (projectPath.empty() || index < 0)
            {
                return nullptr;
            }
            std::error_code ec;
            const std::vector<std::string> vScenes =
                quark::CSceneFiles::Find(projectPath, quark::ESceneSearch::PROJECT_AND_RESOURCES, ec);
            if (index >= static_cast<int>(vScenes.size()))
            {
                return nullptr;
            }
            static thread_local std::string s_LastScenePath;
            s_LastScenePath = vScenes[static_cast<size_t>(index)];
            return s_LastScenePath.c_str();
        };

        g_SceneCallbacks.pfnDontDestroyOnLoad = [](CScriptEntity* pEntity)
        {
            if (pEntity && pEntity->GetId() >= 0)
            {
                CScriptEngine::Get().MarkDontDestroyOnLoad(pEntity->GetId());
            }
        };

        g_SceneCallbacks.pfnSetPersistentString = [](const char* pKey, const char* pValue)
        {
            if (pKey && pKey[0] != '\0')
            {
                CScriptEngine::Get().GetPersistentData().SetString(pKey, pValue ? pValue : "");
            }
        };

        g_SceneCallbacks.pfnGetPersistentString = [](const char* pKey, char* pOutBuffer, int bufferSize) -> bool
        {
            if (!pKey || !pOutBuffer || bufferSize <= 0)
            {
                return false;
            }
            std::string value;
            if (!CScriptEngine::Get().GetPersistentData().GetString(pKey, value))
            {
                return false;
            }
            std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", value.c_str());
            return true;
        };

        g_SceneCallbacks.pfnSetPersistentInt = [](const char* pKey, int value)
        {
            if (pKey && pKey[0] != '\0')
            {
                CScriptEngine::Get().GetPersistentData().SetInt(pKey, value);
            }
        };

        g_SceneCallbacks.pfnGetPersistentInt = [](const char* pKey, int defaultValue) -> int
        {
            if (!pKey || pKey[0] == '\0')
            {
                return defaultValue;
            }
            return CScriptEngine::Get().GetPersistentData().GetInt(pKey, defaultValue);
        };

        g_SceneCallbacks.pfnSetPersistentFloat = [](const char* pKey, float value)
        {
            if (pKey && pKey[0] != '\0')
            {
                CScriptEngine::Get().GetPersistentData().SetFloat(pKey, value);
            }
        };

        g_SceneCallbacks.pfnGetPersistentFloat = [](const char* pKey, float defaultValue) -> float
        {
            if (!pKey || pKey[0] == '\0')
            {
                return defaultValue;
            }
            return CScriptEngine::Get().GetPersistentData().GetFloat(pKey, defaultValue);
        };

        g_SceneCallbacks.pfnSetPersistentBool = [](const char* pKey, bool value)
        {
            if (pKey && pKey[0] != '\0')
            {
                CScriptEngine::Get().GetPersistentData().SetBool(pKey, value);
            }
        };

        g_SceneCallbacks.pfnGetPersistentBool = [](const char* pKey, bool defaultValue) -> bool
        {
            if (!pKey || pKey[0] == '\0')
            {
                return defaultValue;
            }
            return CScriptEngine::Get().GetPersistentData().GetBool(pKey, defaultValue);
        };

        g_SceneCallbacks.pfnHasPersistentKey = [](const char* pKey) -> bool
        {
            if (!pKey || pKey[0] == '\0')
            {
                return false;
            }
            return CScriptEngine::Get().GetPersistentData().HasKey(pKey);
        };

        g_SceneCallbacks.pfnRemovePersistentKey = [](const char* pKey)
        {
            if (pKey && pKey[0] != '\0')
            {
                CScriptEngine::Get().GetPersistentData().RemoveKey(pKey);
            }
        };

        g_SceneCallbacks.pfnClearPersistentData = []()
        {
            CScriptEngine::Get().GetPersistentData().Clear();
        };

        g_SceneCallbacks.pfnGetEntityScript = [](CScriptEntity* pEntity) -> IScript*
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return nullptr;
            }
            CScriptComponent* pComp = pEntity->GetRawEntity()->GetScriptComponent();
            return pComp ? pComp->m_pInstance : nullptr;
        };

        g_SceneCallbacks.pfnGetWorldPosition = [](CScriptEntity* pEntity) -> Vec3
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pEntity || !pEntity->GetRawEntity())
            {
                return Vec3{ 0.0f, 0.0f, 0.0f };
            }
            const int entityIdx = quark::IndexOfEntity(*pScene, *pEntity->GetRawEntity());
            if (entityIdx < 0)
            {
                CTransformComponent* pTr = pEntity->GetRawEntity()->GetTransformComponent();
                return pTr ? pTr->m_Position : Vec3{ 0.0f, 0.0f, 0.0f };
            }
            const Mat4 world = quark::ComposeWorld(*pScene, entityIdx);
            return Vec3{ world.m[12], world.m[13], world.m[14] };
        };

        g_SceneCallbacks.pfnSetParent = [](CScriptEntity* pEntity, CScriptEntity* pParent, bool keepWorldTransform)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            const int childIdx = quark::IndexOfEntity(*pScene, *pEntity->GetRawEntity());
            if (childIdx < 0)
            {
                return;
            }
            CEntity& childEntity = pScene->m_vEntities[static_cast<size_t>(childIdx)];
            const int newParentId = (pParent && pParent->GetRawEntity()) ? pParent->GetRawEntity()->m_Id : -1;
            if (newParentId == childEntity.m_Id)
            {
                return;
            }
            if (keepWorldTransform)
            {
                const Mat4 childWorld = quark::ComposeWorld(*pScene, childIdx);
                childEntity.m_ParentId = newParentId;
                const Mat4 parentWorld = quark::ParentWorld(*pScene, childEntity);
                if (CTransformComponent* pTr = childEntity.GetTransformComponent())
                {
                    quark::DecomposeLocal(parentWorld, childWorld, *pTr);
                    pTr->m_HasLocalMatrixOverride = false;
                }
            }
            else
            {
                childEntity.m_ParentId = newParentId;
            }
            pScene->BumpTransformRevision();
        };

        g_SceneCallbacks.pfnGetParent = [](CScriptEntity* pEntity) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pEntity || !pEntity->GetRawEntity())
            {
                return nullptr;
            }
            const int parentId = pEntity->GetRawEntity()->m_ParentId;
            if (parentId < 0)
            {
                return nullptr;
            }
            const int parentIdx = pScene->FindEntityIndexById(parentId);
            if (parentIdx < 0)
            {
                return nullptr;
            }
            return AcquireScriptEntity(pScene->m_vEntities[static_cast<size_t>(parentIdx)]);
        };

        g_SceneCallbacks.pfnGetChildren = [](CScriptEntity* pEntity, CScriptEntity** ppOutChildren, int maxCount) -> int
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pEntity || !pEntity->GetRawEntity())
            {
                return 0;
            }
            const int myId = pEntity->GetRawEntity()->m_Id;
            int count = 0;
            for (auto& candidate : pScene->m_vEntities)
            {
                if (candidate.m_ParentId == myId && !CScriptEngine::Get().IsEntityPendingDestroy(candidate.m_Id))
                {
                    if (ppOutChildren && count < maxCount)
                    {
                        ppOutChildren[count] = AcquireScriptEntity(candidate);
                    }
                    ++count;
                }
            }
            return count;
        };

        g_SceneCallbacks.pfnSetEntityActive = [](CScriptEntity* pEntity, bool active)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            CScriptEngine::SetEntityComponentsEnabled(*pEntity->GetRawEntity(), active);
        };

        g_SceneCallbacks.pfnIsEntityActive = [](CScriptEntity* pEntity) -> bool
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return false;
            }
            CEntity* pRaw = pEntity->GetRawEntity();
            if (CMeshComponent* pMesh = pRaw->GetMeshComponent())
            {
                return pMesh->m_Enabled;
            }
            if (CScriptComponent* pSc = pRaw->GetScriptComponent())
            {
                return pSc->m_Enabled;
            }
            if (CLightComponent* pLight = pRaw->GetLightComponent())
            {
                return pLight->m_Enabled;
            }
            if (CTextComponent* pText = pRaw->GetTextComponent())
            {
                return pText->m_Enabled;
            }
            if (CPanelComponent* pPanel = pRaw->GetPanelComponent())
            {
                return pPanel->m_Enabled;
            }
            if (CCanvasComponent* pCanvas = pRaw->GetCanvasComponent())
            {
                return pCanvas->m_Enabled;
            }
            return true;
        };

        g_SceneCallbacks.pfnLoadSceneAsync = [](const char* pScenePath, ESceneLoadMode mode) -> std::uint64_t
        {
            return pScenePath ? CScriptEngine::Get().RequestLoadSceneAsync(pScenePath, mode) : 0;
        };

        g_SceneCallbacks.pfnGetSceneLoadState = [](std::uint64_t operationId, float* pOutProgress) -> ESceneLoadState
        {
            float progress = 0.0f;
            const ESceneLoadState state = CScriptEngine::Get().GetSceneLoader().GetState(operationId, progress);
            if (pOutProgress)
            {
                *pOutProgress = progress;
            }
            return state;
        };

        g_SceneCallbacks.pfnSetSceneActivationAllowed = [](std::uint64_t operationId, bool allowed)
        {
            CScriptEngine::Get().GetSceneLoader().SetActivationAllowed(operationId, allowed);
        };

        g_SceneCallbacks.pfnLoadSceneAdditive = [](const char* pScenePath) -> bool
        {
            return pScenePath && CScriptEngine::Get().RequestLoadSceneAdditive(pScenePath);
        };

        g_SceneCallbacks.pfnUnloadScene = [](const char* pScenePath) -> bool
        {
            return pScenePath && CScriptEngine::Get().RequestUnloadScene(pScenePath);
        };

        g_SceneCallbacks.pfnGetLoadedScenePath = [](int index) -> const char*
        {
            return CScriptEngine::Get().GetLoadedScenePath(index);
        };
    }
} // quark::script
