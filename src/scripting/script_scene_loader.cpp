#include "scripting/script_scene_loader.h"

#include "engine/component_factory_registry.h"
#include "engine/entity_resources.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace quark::script
{
    namespace
    {
        constexpr float PARSED_PROGRESS = 0.1f;

        double GetSeconds()
        {
            return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        void ReleaseScene(CScene& scene)
        {
            for (CEntity& entity : scene.m_vEntities)
            {
                ReleaseEntityResources(entity);
            }
            scene.m_vEntities.clear();
        }

        SParsedSceneDocument ReadSceneFile(const std::string& path)
        {
            std::ifstream sceneFile(path);
            if (!sceneFile.is_open())
            {
                throw std::runtime_error("the file cannot be opened");
            }
            std::stringstream buffer;
            buffer << sceneFile.rdbuf();
            SParsedSceneDocument document = CSceneDocument::Parse(buffer.str());
            if (!document.m_IsValid)
            {
                throw std::runtime_error("the file is not a valid scene");
            }
            return document;
        }
    } // anonymous

    CScriptSceneLoader::~CScriptSceneLoader()
    {
        Clear();
    }

    bool CScriptSceneLoader::Load(const std::string& path, const FRestoreEntity& restoreEntity, CScene& outScene,
                                  std::string& outError)
    {
        try
        {
            return Load(ReadSceneFile(path), restoreEntity, outScene, outError);
        }
        catch (const std::exception& exception)
        {
            outError = exception.what();
            return false;
        }
    }

    bool CScriptSceneLoader::Load(SParsedSceneDocument document, const FRestoreEntity& restoreEntity, CScene& outScene,
                                  std::string& outError)
    {
        if (!document.m_IsValid)
        {
            outError = "the file is damaged";
            return false;
        }
        SOperation operation;
        operation.m_Result.m_Scene.m_pComponentRegistry = outScene.m_pComponentRegistry;
        operation.m_Document = std::move(document);
        try
        {
            PrepareEntities(operation, restoreEntity, std::numeric_limits<double>::max());
        }
        catch (const std::exception& exception)
        {
            outError = exception.what();
            ReleaseScene(operation.m_Result.m_Scene);
            return false;
        }
        outScene.m_vEntities = std::move(operation.m_Result.m_Scene.m_vEntities);
        outScene.m_Fog = operation.m_Result.m_Scene.m_Fog;
        return true;
    }

    std::uint64_t CScriptSceneLoader::Start(const std::string& path, ESceneLoadMode mode,
                                            CComponentFactoryRegistry* pRegistry)
    {
        auto pOperation = std::make_unique<SOperation>();
        pOperation->m_Result.m_OperationId = m_NextId++;
        pOperation->m_Result.m_Path = path;
        pOperation->m_Result.m_Mode = mode;
        pOperation->m_Result.m_Scene.m_pComponentRegistry = pRegistry;
        pOperation->m_Parsing = std::async(std::launch::async, ReadSceneFile, path);
        m_vOperations.push_back(std::move(pOperation));
        return m_vOperations.back()->m_Result.m_OperationId;
    }

    ESceneLoadState CScriptSceneLoader::GetState(std::uint64_t operationId, float& outProgress) const
    {
        for (const std::unique_ptr<SOperation>& pOperation : m_vOperations)
        {
            if (pOperation->m_Result.m_OperationId != operationId)
            {
                continue;
            }
            const size_t entityCount = pOperation->m_Parsed ? pOperation->m_Document.m_Document["entities"].size() : 0;
            outProgress = pOperation->m_Parsed ? PARSED_PROGRESS : 0.0f;
            if (entityCount > 0)
            {
                outProgress += (1.0f - PARSED_PROGRESS) * static_cast<float>(pOperation->m_NextEntity) /
                    static_cast<float>(entityCount);
            }
            if (pOperation->m_State == ESceneLoadState::READY)
            {
                outProgress = 1.0f;
            }
            return pOperation->m_State;
        }
        const auto iterator = m_FinishedStates.find(operationId);
        const ESceneLoadState state = iterator != m_FinishedStates.end() ? iterator->second : ESceneLoadState::NONE;
        outProgress = state == ESceneLoadState::DONE ? 1.0f : 0.0f;
        return state;
    }

    void CScriptSceneLoader::SetActivationAllowed(std::uint64_t operationId, bool allowed)
    {
        for (const std::unique_ptr<SOperation>& pOperation : m_vOperations)
        {
            if (pOperation->m_Result.m_OperationId == operationId)
            {
                pOperation->m_ActivationAllowed = allowed;
            }
        }
    }

    void CScriptSceneLoader::PrepareEntities(SOperation& operation, const FRestoreEntity& restoreEntity,
                                             double deadline)
    {
        CScene& scene = operation.m_Result.m_Scene;
        const CComponentFactoryRegistry defaultFactories;
        const CComponentFactoryRegistry& factories =
            scene.m_pComponentRegistry ? *scene.m_pComponentRegistry : defaultFactories;
        const nlohmann::json& entities = operation.m_Document.m_Document["entities"];
        scene.m_vEntities.reserve(entities.size());
        while (operation.m_NextEntity < entities.size())
        {
            const size_t index = operation.m_NextEntity++;
            scene.m_vEntities.push_back(
                CSceneDocument::DeserializeEntity(entities[index], static_cast<int>(index), factories));
            if (restoreEntity)
            {
                restoreEntity(scene.m_vEntities.back());
            }
            if (GetSeconds() >= deadline)
            {
                break;
            }
        }
        if (operation.m_NextEntity >= entities.size())
        {
            CSceneDocument::DeserializeRenderSettings(operation.m_Document.m_Document, scene);
            operation.m_State = ESceneLoadState::READY;
        }
    }

    std::vector<std::string> CScriptSceneLoader::Update(const FRestoreEntity& restoreEntity, float budgetSeconds)
    {
        std::vector<std::string> vErrors;
        const double deadline = GetSeconds() + static_cast<double>(budgetSeconds);
        for (std::unique_ptr<SOperation>& pOperation : m_vOperations)
        {
            SOperation& operation = *pOperation;
            if (operation.m_State != ESceneLoadState::LOADING)
            {
                continue;
            }
            try
            {
                if (!operation.m_Parsed)
                {
                    if (operation.m_Parsing.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                    {
                        continue;
                    }
                    operation.m_Document = operation.m_Parsing.get();
                    operation.m_Parsed = true;
                }
                PrepareEntities(operation, restoreEntity, deadline);
            }
            catch (const std::exception& exception)
            {
                vErrors.push_back("Cannot load the scene '" + operation.m_Result.m_Path + "': " + exception.what());
                ReleaseScene(operation.m_Result.m_Scene);
                m_FinishedStates[operation.m_Result.m_OperationId] = ESceneLoadState::FAILED;
                pOperation.reset();
            }
            if (GetSeconds() >= deadline)
            {
                break;
            }
        }
        std::erase(m_vOperations, nullptr);
        return vErrors;
    }

    std::optional<CScriptSceneLoader::SLoadedScene> CScriptSceneLoader::TakeReady()
    {
        const auto iterator =
            std::find_if(m_vOperations.begin(), m_vOperations.end(),
                         [](const std::unique_ptr<SOperation>& pOperation)
                         {
                             return pOperation->m_State == ESceneLoadState::READY && pOperation->m_ActivationAllowed;
                         });
        if (iterator == m_vOperations.end())
        {
            return std::nullopt;
        }
        std::optional<SLoadedScene> loaded = std::move((*iterator)->m_Result);
        m_vOperations.erase(iterator);
        m_FinishedStates[loaded->m_OperationId] = ESceneLoadState::DONE;
        return loaded;
    }

    void CScriptSceneLoader::Clear()
    {
        for (const std::unique_ptr<SOperation>& pOperation : m_vOperations)
        {
            ReleaseScene(pOperation->m_Result.m_Scene);
        }
        m_vOperations.clear();
        m_FinishedStates.clear();
    }
} // quark::script
