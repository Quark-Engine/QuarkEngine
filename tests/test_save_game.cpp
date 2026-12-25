#include "test_harness.h"

#include "QuarkEngine/SDK.h"
#include "component.h"
#include "engine/scene_document.h"
#include "entity.h"
#include "nlohmann/json.hpp"
#include "scene.h"
#include "scripting/save_store.h"
#include "scripting/script_engine.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    constexpr float STEP = 1.0f / 60.0f;

    class CHeroScript : public IScript
    {
    public:
        static CHeroScript* s_pInstance;

        float m_Health = 100.0f;
        int m_Level = 1;
        bool m_HasKey = false;
        std::string m_Title = "Rookie";
        Vec3 m_Checkpoint = { 0.0f, 0.0f, 0.0f };
        SEntityRef m_Target;
        SPrefabRef m_Weapon;
        std::vector<std::string> m_vItems;
        CScriptEntity* m_pFriend = nullptr;
        bool m_WasLoading = false;
        float m_HealthInCreate = 0.0f;
        int m_LoadCalls = 0;

        QUARK_PROPERTIES(QUARK_FIELD(m_Health), QUARK_FIELD(m_Level), QUARK_FIELD(m_HasKey), QUARK_FIELD(m_Title),
                         QUARK_FIELD(m_Checkpoint), QUARK_FIELD(m_Target), QUARK_FIELD(m_Weapon))

        void OnCreate() override
        {
            s_pInstance = this;
            m_HealthInCreate = m_Health;
        }

        void OnStart() override
        {
            m_WasLoading = SaveGame::IsLoading();
            m_Level = 1;
            m_Entity->GetTransform().position = { 0.0f, 0.0f, 0.0f };
            UI::SetText(Scene::FindEntityByName("Label"), "Start");
            if (!SaveGame::IsLoading())
            {
                Scene::CreateEntity("Spawned");
            }
        }

        void OnSave(CSaveData& data) override
        {
            data.SetStringList("Items", m_vItems);
            data.SetEntity("Friend", m_pFriend);
        }

        void OnLoad(const CSaveData& data) override
        {
            ++m_LoadCalls;
            m_vItems = data.GetStringList("Items");
            m_pFriend = data.GetEntity("Friend");
        }
    };

    CHeroScript* CHeroScript::s_pInstance = nullptr;

    class CSaveFolder
    {
    public:
        CSaveFolder() : m_Root(fs::temp_directory_path() / "quark_save_game_test")
        {
            std::error_code error;
            fs::remove_all(m_Root, error);
            fs::create_directories(m_Root, error);
            quark::script::CScriptEngine::Get().SetPersistentDataPathOverride(m_Root.generic_string());
        }

        ~CSaveFolder()
        {
            quark::script::CScriptEngine::Get().SetPersistentDataPathOverride("");
            std::error_code error;
            fs::remove_all(m_Root, error);
        }

        CSaveFolder(const CSaveFolder&) = delete;
        CSaveFolder& operator=(const CSaveFolder&) = delete;

        fs::path GetFile(const std::string& name) const
        {
            return m_Root / "saves" / name;
        }

        std::string AddScene(const std::string& name, const CScene& scene) const
        {
            const fs::path path = m_Root / name;
            std::ofstream output(path);
            output << quark::CSceneDocument::Serialize(scene);
            return path.string();
        }

        std::string GetRoot() const
        {
            return m_Root.string();
        }

    private:
        fs::path m_Root;
    };

    class CPlaySession
    {
    public:
        CPlaySession(CScene& scene, const std::string& projectPath, const std::string& scenePath) : m_Scene(scene)
        {
            quark::script::CScriptEngine::Get().StartPlay(m_Scene, projectPath, nullptr, scenePath);
        }

        ~CPlaySession()
        {
            quark::script::CScriptEngine::Get().StopPlay(m_Scene);
        }

        CPlaySession(const CPlaySession&) = delete;
        CPlaySession& operator=(const CPlaySession&) = delete;

        void Step()
        {
            quark::script::CScriptEngine::Get().UpdatePlay(m_Scene, STEP);
        }

    private:
        CScene& m_Scene;
    };

    CEntity& AddEntity(CScene& scene, const std::string& name)
    {
        CEntity entity(static_cast<int>(scene.m_vEntities.size()));
        entity.m_Name = name;
        scene.m_vEntities.push_back(std::move(entity));
        return scene.m_vEntities.back();
    }

    template <typename TComponent> TComponent& AddComponent(CEntity& entity)
    {
        auto pComponent = std::make_shared<TComponent>();
        entity.GetComponents()->AddComponent(pComponent);
        return *pComponent;
    }

    void BuildHeroScene(CScene& scene)
    {
        quark::script::CScriptRegistry::Get().Register(
            "CHeroScript",
            []() -> IScript*
            {
                return new CHeroScript();
            },
            [](IScript* pScript)
            {
                delete pScript;
            });
        AddEntity(scene, "Crate");
        CEntity& hero = AddEntity(scene, "Hero");
        AddComponent<CScriptComponent>(hero).m_ScriptName = "CHeroScript";
        AddComponent<CRigidbody2DComponent>(hero).m_GravityScale = 0.0f;
        AddComponent<CTextComponent>(AddEntity(scene, "Label")).m_Text = "Design";
        AddEntity(scene, "Enemy");
        AddEntity(scene, "Friend");
    }
} // anonymous

TEST(SaveGame, RestoresEntitiesFieldsAndCustomData)
{
    const CSaveFolder folder;
    CScene scene;
    BuildHeroScene(scene);
    const CPlaySession session(scene, folder.GetRoot(), folder.AddScene("main.json", scene));

    CHeroScript* pHero = CHeroScript::s_pInstance;
    CHECK(scene.m_vEntities.size() == 6);
    pHero->m_Health = 35.5f;
    pHero->m_Level = 7;
    pHero->m_HasKey = true;
    pHero->m_Title = "Рыцарь \"A\"";
    pHero->m_Checkpoint = { 1.0f, 2.0f, 3.0f };
    pHero->m_Weapon.m_Path = "prefabs/sword.json";
    pHero->m_vItems = { "Sword", "Potion" };
    pHero->m_pFriend = Scene::FindEntityByName("Friend");
    pHero->m_Target.m_pResolved = Scene::FindEntityByName("Enemy");
    pHero->m_Entity->GetTransform().position = { 4.0f, 5.0f, 6.0f };
    Rigidbody2D::SetVelocity(pHero->m_Entity, { 3.0f, -2.0f });
    UI::SetText(Scene::FindEntityByName("Label"), "Score: 50");
    SceneManager::DontDestroyOnLoad(Scene::FindEntityByName("Friend"));
    SceneManager::SetInt("Runs", 3);
    Time::SetTimeScale(0.5f);
    Scene::Destroy(Scene::FindEntityByName("Crate"));
    CHECK(SaveGame::Save("slot1", "Forest"));

    pHero->m_Level = 9;
    Time::SetTimeScale(1.0f);
    SceneManager::SetInt("Runs", 4);
    Scene::CreateEntity("Later");
    CHECK(SaveGame::Load("slot1"));

    pHero = CHeroScript::s_pInstance;
    CHECK(!SaveGame::IsLoading());
    CHECK(scene.m_vEntities.size() == 5 && !Scene::FindEntityByName("Crate") && !Scene::FindEntityByName("Later"));
    CHECK(Scene::FindEntityByName("Spawned") != nullptr);
    CHECK(pHero->m_WasLoading && pHero->m_LoadCalls == 1 && pHero->m_HealthInCreate == 35.5f);
    CHECK(pHero->m_Health == 35.5f && pHero->m_Level == 7 && pHero->m_HasKey);
    CHECK(pHero->m_Title == "Рыцарь \"A\"" && pHero->m_Checkpoint.z == 3.0f);
    CHECK(pHero->m_Weapon.m_Path == "prefabs/sword.json");
    CHECK(pHero->m_vItems == std::vector<std::string>({ "Sword", "Potion" }));
    CHECK(pHero->m_pFriend && pHero->m_pFriend->GetName() == "Friend");
    CHECK(pHero->m_Target.m_pResolved && pHero->m_Target.m_pResolved->GetName() == "Enemy");
    CHECK(pHero->m_Entity->GetTransform().position.y == 5.0f);
    CHECK(Rigidbody2D::GetVelocity(pHero->m_Entity).x == 3.0f);
    CHECK(UI::GetText(Scene::FindEntityByName("Label")) == "Score: 50");
    CHECK(Time::GetTimeScale() == 0.5f && SceneManager::GetInt("Runs") == 3);
    CHECK(SceneManager::GetActiveSceneName() == "main");

    CHECK(SceneManager::LoadScene("main.json"));
    CHECK(scene.m_vEntities.size() == 7);
}

TEST(SaveGame, KeepsDisabledScriptsStarted)
{
    const CSaveFolder folder;
    CScene scene;
    BuildHeroScene(scene);
    const CPlaySession session(scene, folder.GetRoot(), folder.AddScene("main.json", scene));
    CHeroScript::s_pInstance->m_Entity->SetActive(false);
    CHECK(SaveGame::Save("disabled") && SaveGame::Load("disabled"));
    CHECK(CHeroScript::s_pInstance->m_WasLoading && CHeroScript::s_pInstance->m_LoadCalls == 1);
    CHECK(!scene.m_vEntities[1].GetScriptComponent()->m_Enabled);
}

TEST(SaveGame, KeepsAnimatorState)
{
    CAnimatorComponent animator;
    animator.m_Runtime.m_Started = true;
    animator.m_Runtime.m_vParameters = { 1.0f, 0.25f };
    quark::SAnimatorLayerRuntime layer;
    layer.m_State = 2;
    layer.m_Time = 0.75f;
    layer.m_NextState = 3;
    layer.m_TransitionTime = 0.1f;
    layer.m_Weight = 0.5f;
    animator.m_Runtime.m_vLayers = { layer };
    nlohmann::json state;
    animator.SaveState(state);

    CAnimatorComponent loaded;
    loaded.LoadState(nlohmann::json::parse(state.dump()));
    CHECK(loaded.m_Runtime.m_Started && loaded.m_Runtime.m_vParameters == animator.m_Runtime.m_vParameters);
    CHECK(loaded.m_Runtime.m_vLayers.size() == 1);
    if (loaded.m_Runtime.m_vLayers.size() == 1)
    {
        const quark::SAnimatorLayerRuntime& result = loaded.m_Runtime.m_vLayers[0];
        CHECK(result.m_State == 2 && result.m_NextState == 3 && result.m_Time == 0.75f);
        CHECK(result.m_TransitionTime == 0.1f && result.m_Weight == 0.5f);
    }
}

TEST(SaveGame, SavesBeforeAnotherSceneLoads)
{
    const CSaveFolder folder;
    CScene room;
    AddEntity(room, "Room");
    folder.AddScene("room.json", room);
    CScene scene;
    BuildHeroScene(scene);
    CPlaySession session(scene, folder.GetRoot(), folder.AddScene("main.json", scene));

    int savedEvents = 0;
    EventBus::Subscribe(SaveGame::SAVED_EVENT,
                        [&savedEvents](const std::string& slot)
                        {
                            savedEvents += slot == "auto" ? 1 : 0;
                        });
    CHeroScript::s_pInstance->Invoke(0.0f,
                                     []()
                                     {
                                         SceneManager::LoadSceneAdditive("room.json");
                                         SaveGame::Save("auto");
                                         SceneManager::LoadScene("room.json");
                                     });
    for (int i = 0; i < 3; ++i)
    {
        session.Step();
    }
    CHECK(savedEvents == 1 && SaveGame::HasSave("auto"));
    CHECK(scene.m_vEntities.size() == 1 && SceneManager::GetActiveSceneName() == "room");

    CHECK(SaveGame::Load("auto"));
    CHECK(Scene::FindEntityByName("Hero") != nullptr && SceneManager::GetActiveSceneName() == "main");

    CHECK(SceneManager::LoadSceneAdditive("room.json"));
    CHECK(SaveGame::Save("two"));
    CHECK(SceneManager::UnloadScene("room.json"));
    CHECK(SaveGame::Load("two"));
    CHECK(SceneManager::GetLoadedScenes().size() == 2 && Scene::FindEntityByName("Room") != nullptr);
    CHECK(SceneManager::UnloadScene("room.json"));
    CHECK(Scene::FindEntityByName("Room") == nullptr && Scene::FindEntityByName("Hero") != nullptr);
}

TEST(SaveGame, KeepsTheGameWhenASaveIsDamaged)
{
    const CSaveFolder folder;
    CScene scene;
    BuildHeroScene(scene);
    const CPlaySession session(scene, folder.GetRoot(), folder.AddScene("main.json", scene));

    int failedEvents = 0;
    EventBus::Subscribe(SaveGame::FAILED_EVENT,
                        [&failedEvents](const std::string&)
                        {
                            ++failedEvents;
                        });
    CHECK(!SaveGame::Load("missing"));
    CHECK(SaveGame::Save("слот 1", "Привет"));
    CHECK(fs::exists(folder.GetFile("").parent_path()));
    const std::vector<SSaveSlot> vSlots = SaveGame::GetSlots();
    CHECK(vSlots.size() == 1);
    if (vSlots.size() == 1)
    {
        CHECK(vSlots[0].m_Name == "слот 1" && vSlots[0].m_Description == "Привет");
        CHECK(vSlots[0].m_SceneName == "main" && vSlots[0].m_Time > 1700000000);
    }

    CHECK(SaveGame::Save("broken"));
    fs::resize_file(folder.GetFile("broken.save"), fs::file_size(folder.GetFile("broken.save")) / 2);
    const CHeroScript* pHero = CHeroScript::s_pInstance;
    CHECK(!SaveGame::Load("broken"));
    CHECK(failedEvents == 1 && CHeroScript::s_pInstance == pHero && scene.m_vEntities.size() == 6);

    {
        std::ofstream future(folder.GetFile("future.save"));
        future << "{\"format\":\"quark-save\",\"version\":99}\n{}";
        std::ofstream foreign(folder.GetFile("foreign.save"));
        foreign << "hello";
    }
    CHECK(!SaveGame::Load("future") && !SaveGame::Load("foreign"));
    CHECK(SaveGame::GetSlots().size() == 2);
    CHECK(SaveGame::Delete("broken") && !SaveGame::HasSave("broken") && !SaveGame::Delete("broken"));
}

TEST(SaveGame, RejectsUnsafeSlotNames)
{
    using quark::script::CSaveStore;
    for (const char* pName :
         { "", ".", "..", "../x", "a/b", "a\\b", "c:x", "a?", " a", "a.", "a ", "NUL", "com1.x", "line\nbreak" })
    {
        CHECK(!CSaveStore::IsValidSlot(pName));
    }
    for (const char* pName : { "slot1", "Quick save", "auto-2.b", "console", "Сохранение" })
    {
        CHECK(CSaveStore::IsValidSlot(pName));
    }
}

TEST(SaveGame, DataReturnsDefaultsForMissingAndForeignTypes)
{
    CSaveData data;
    data.SetInt("Coins", 5);
    data.SetFloatList("Times", { 1.5f, 2.5f });
    CHECK(data.GetFloat("Coins") == 5.0f && data.GetString("Coins", "none") == "none");
    CHECK(data.GetInt("Missing", 8) == 8 && !data.HasKey("Missing") && data.HasKey("Coins"));
    CHECK(data.GetFloatList("Times").size() == 2 && data.GetEntity("Coins") == nullptr);

    double precise = 0.0;
    long long large = 0;
    quark::script::detail::SaveField(data, "Precise", 0.1);
    quark::script::detail::SaveField(data, "Large", 5000000000LL);
    quark::script::detail::LoadField(data, "Precise", precise);
    quark::script::detail::LoadField(data, "Large", large);
    CHECK(precise == 0.1 && large == 5000000000LL && data.GetInt("Large", -1) == -1);
}
