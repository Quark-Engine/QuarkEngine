#include "scripting/script_engine.h"

#include "component.h"
#include "engine/component_state.h"
#include "engine/json_fields.h"
#include "engine/scene_document.h"
#include "entity.h"
#include "nlohmann/json.hpp"
#include "QuarkEngine/SDK.h"
#include "scene.h"
#include "scripting/save_data_json.h"
#include "scripting/save_store.h"
#include "scripting/script_call_guard.h"
#include "scripting/script_component.h"

#include <algorithm>
#include <cstddef>
#include <ctime>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace quark::script
{
    namespace
    {
        constexpr const char* SAVE_KEY = "save";

        const nlohmann::json& FindObject(const nlohmann::json& json, const char* pKey)
        {
            static const nlohmann::json s_Empty = nlohmann::json::object();
            const auto it = json.find(pKey);
            return it != json.end() && it->is_object() ? *it : s_Empty;
        }
    } // anonymous

    CSaveStore CScriptEngine::GetSaveStore() const
    {
        return CSaveStore(fs::path(GetPersistentDataPath()) / "saves");
    }

    bool CScriptEngine::RequestSaveGame(const std::string& slot, const std::string& description)
    {
        if (!m_pActiveScene)
        {
            return false;
        }
        if (!CSaveStore::IsValidSlot(slot))
        {
            LogMessage(EScriptLogLevel::ERR, "SaveGame::Save: '" + slot + "' cannot be used as a slot name");
            return false;
        }
        return QueueSceneRequest({ ESceneRequestType::SAVE_GAME, slot, description });
    }

    bool CScriptEngine::RequestLoadGame(const std::string& slot)
    {
        if (!m_pActiveScene)
        {
            return false;
        }
        const bool isPending =
            std::any_of(m_vPendingSceneRequests.begin(), m_vPendingSceneRequests.end(),
                        [&slot](const SSceneRequest& request)
                        {
                            return request.m_Type == ESceneRequestType::SAVE_GAME && request.m_Path == slot;
                        });
        SSaveSlot header;
        std::string error;
        if (!isPending && !GetSaveStore().Read(slot, header, nullptr, error))
        {
            LogMessage(EScriptLogLevel::ERR, "SaveGame::Load: cannot load '" + slot + "': " + error);
            return false;
        }
        return QueueSceneRequest({ ESceneRequestType::LOAD_GAME, slot });
    }

    bool CScriptEngine::SaveGameNow(CScene& scene, const SSceneRequest& request)
    {
        FlushPendingDestroys(scene);
        SSaveSlot slot;
        slot.m_Name = request.m_Path;
        slot.m_Description = request.m_Description;
        slot.m_SceneName = m_ActiveSceneName;
        slot.m_Time = static_cast<std::int64_t>(std::time(nullptr));
        std::string error;
        bool isSaved = false;
        try
        {
            const std::string state = CaptureGame(scene).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
            isSaved = GetSaveStore().Write(slot, state, error);
        }
        catch (const std::exception& exception)
        {
            error = exception.what();
        }
        if (isSaved)
        {
            LogMessage(EScriptLogLevel::INFO, "Saved the game: " + slot.m_Name);
        }
        else
        {
            LogMessage(EScriptLogLevel::ERR, "Cannot save the game '" + slot.m_Name + "': " + error);
        }
        EmitEvent(isSaved ? SaveGame::SAVED_EVENT : SaveGame::FAILED_EVENT, slot.m_Name.c_str());
        return isSaved;
    }

    nlohmann::json CScriptEngine::CaptureGame(CScene& scene)
    {
        std::vector<CSaveData> vScriptData(scene.m_vEntities.size());
        for (size_t i = 0; i < vScriptData.size(); ++i)
        {
            const CScriptComponent* pScript = scene.m_vEntities[i].GetScriptComponent();
            if (IScript* pInstance = pScript ? pScript->m_pInstance : nullptr)
            {
                CScriptCallGuard::Run(pInstance, "OnSave",
                                      [&]()
                                      {
                                          pInstance->OnSave(vScriptData[i]);
                                      });
            }
        }
        vScriptData.resize(scene.m_vEntities.size());

        nlohmann::json game = CSceneDocument::ToJson(scene);
        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            const CEntity& entity = scene.m_vEntities[i];
            nlohmann::json state = nlohmann::json::object();
            component_state::Save(entity, state);
            state["loaded_scene"] = entity.m_LoadedSceneId;
            state["persistent"] = m_DontDestroyEntityIds.contains(entity.m_Id);
            const CScriptComponent* pScript = entity.GetScriptComponent();
            if (pScript && pScript->m_pInstance)
            {
                CSaveData fields;
                SaveScriptFields(*pScript, fields);
                state["started"] = pScript->m_IsStarted;
                state["fields"] = save_data::ToJson(fields);
                state["data"] = save_data::ToJson(vScriptData[i]);
            }
            game["entities"][i][SAVE_KEY] = std::move(state);
        }

        nlohmann::json additiveScenes = nlohmann::json::array();
        for (const SAdditiveScene& additive : m_vAdditiveScenes)
        {
            additiveScenes.push_back({ { "id", additive.m_Id }, { "path", additive.m_Path } });
        }
        game[SAVE_KEY] = { { "scene_path", m_ActiveScenePath },
                           { "additive_scenes", std::move(additiveScenes) },
                           { "persistent_data", m_PersistentData.ToJson() },
                           { "time", m_Clock.m_AccumulatedTime },
                           { "time_scale", m_Clock.m_TimeScale } };
        return game;
    }

    bool CScriptEngine::LoadGameNow(CScene& scene, const std::string& slot)
    {
        SSaveSlot header;
        std::string text;
        std::string error;
        nlohmann::json game;
        CScene loadedScene;
        loadedScene.m_pComponentRegistry = scene.m_pComponentRegistry;
        bool isLoaded = GetSaveStore().Read(slot, header, &text, error);
        if (isLoaded)
        {
            SParsedSceneDocument document = CSceneDocument::Parse(text);
            game = document.m_Document;
            isLoaded = CScriptSceneLoader::Load(std::move(document), m_RestoreEntity, loadedScene, error);
        }
        if (!isLoaded)
        {
            LogMessage(EScriptLogLevel::ERR, "Cannot load the save '" + slot + "': " + error);
            EmitEvent(SaveGame::FAILED_EVENT, slot.c_str());
            return false;
        }

        std::string scenePath;
        json_fields::Read(FindObject(game, SAVE_KEY), "scene_path", scenePath);
        const std::string resolvedPath = ResolveSceneFilePath(scenePath);
        m_SceneLoader.Clear();
        m_DontDestroyEntityIds.clear();
        m_pLoadingGame = &game;
        ReplaceScene(scene, loadedScene, resolvedPath.empty() ? scenePath : resolvedPath);
        m_pLoadingGame = nullptr;
        return true;
    }

    const nlohmann::json& CScriptEngine::FindSavedState(int entityId) const
    {
        const nlohmann::json& entities = (*m_pLoadingGame)["entities"];
        const bool isSaved = entityId >= 0 && static_cast<size_t>(entityId) < entities.size();
        return FindObject(isSaved ? entities[static_cast<size_t>(entityId)] : entities, SAVE_KEY);
    }

    void CScriptEngine::SaveScriptFields(const CScriptComponent& script, CSaveData& data)
    {
        const auto pfnSave = reinterpret_cast<FScriptFieldSaver>(FindScriptSymbol("SaveFields_" + script.m_ScriptName));
        CScriptCallGuard::Run(script.m_pInstance, "SaveProperties",
                              [&]()
                              {
                                  script.m_pInstance->SaveProperties(data);
                                  if (pfnSave)
                                  {
                                      pfnSave(script.m_pInstance, data);
                                  }
                              });
    }

    void CScriptEngine::LoadScriptFields(CEntity& entity)
    {
        const CScriptComponent* pScript = entity.GetScriptComponent();
        IScript* pInstance = pScript ? pScript->m_pInstance : nullptr;
        const CSaveData data = save_data::FromJson(FindObject(FindSavedState(entity.m_Id), "fields"));
        if (!pInstance || data.GetValues().empty())
        {
            return;
        }
        const auto pfnLoad =
            reinterpret_cast<FScriptFieldLoader>(FindScriptSymbol("LoadFields_" + pScript->m_ScriptName));
        CScriptCallGuard::Run(pInstance, "LoadProperties",
                              [&]()
                              {
                                  pInstance->LoadProperties(data);
                                  if (pfnLoad)
                                  {
                                      pfnLoad(pInstance, data);
                                  }
                              });
    }

    void CScriptEngine::RestoreGameState(CScene& scene)
    {
        using namespace quark::json_fields;
        for (CEntity& entity : scene.m_vEntities)
        {
            const nlohmann::json& state = FindSavedState(entity.m_Id);
            component_state::Load(entity, state);
            Read(state, "loaded_scene", entity.m_LoadedSceneId);
            bool isPersistent = false;
            Read(state, "persistent", isPersistent);
            if (isPersistent)
            {
                m_DontDestroyEntityIds.insert(entity.m_Id);
            }
        }
        const nlohmann::json& game = FindObject(*m_pLoadingGame, SAVE_KEY);
        if (const auto it = game.find("additive_scenes"); it != game.end() && it->is_array())
        {
            for (const nlohmann::json& additive : *it)
            {
                SAdditiveScene loaded;
                Read(additive, "id", loaded.m_Id);
                Read(additive, "path", loaded.m_Path);
                m_NextAdditiveSceneId = std::max(m_NextAdditiveSceneId, loaded.m_Id + 1);
                m_vAdditiveScenes.push_back(std::move(loaded));
            }
        }
        m_PersistentData.FromJson(FindObject(game, "persistent_data"));
        if (const auto it = game.find("time"); it != game.end() && it->is_number())
        {
            m_Clock.m_AccumulatedTime = it->get<double>();
        }
    }

    void CScriptEngine::RestoreGameScripts(CScene& scene)
    {
        const nlohmann::json& entities = (*m_pLoadingGame)["entities"];
        for (size_t i = 0; i < scene.m_vEntities.size() && i < entities.size(); ++i)
        {
            CEntity& entity = scene.m_vEntities[i];
            if (IsEntityPendingDestroy(entity.m_Id))
            {
                continue;
            }
            const auto components = entities[i].find("components");
            if (components != entities[i].end() && component_state::RestoreComponents(entity, *components) &&
                m_RestoreEntity)
            {
                m_RestoreEntity(entity);
            }
            component_state::Load(entity, FindSavedState(entity.m_Id));
            LoadScriptFields(entity);
        }
        json_fields::Read(FindObject(*m_pLoadingGame, SAVE_KEY), "time_scale", m_Clock.m_TimeScale);
        m_Clock.m_TimeScale = std::max(0.0f, m_Clock.m_TimeScale);
        for (size_t i = 0; i < scene.m_vEntities.size() && i < entities.size(); ++i)
        {
            const CScriptComponent* pScript = scene.m_vEntities[i].GetScriptComponent();
            IScript* pInstance = pScript ? pScript->m_pInstance : nullptr;
            if (pInstance && IsScriptAlive(pInstance))
            {
                const CSaveData data = save_data::FromJson(FindObject(FindSavedState(static_cast<int>(i)), "data"));
                CScriptCallGuard::Run(pInstance, "OnLoad",
                                      [&]()
                                      {
                                          pInstance->OnLoad(data);
                                      });
            }
        }
    }
} // quark::script
