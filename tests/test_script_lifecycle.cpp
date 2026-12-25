#include "test_harness.h"

#include "QuarkEngine/SDK.h"
#include "engine/console_commands.h"
#include "entity.h"
#include "scene.h"
#include "scripting/script_engine.h"
#include "scripting/script_field_accessors.h"
#include "scripting/script_header_parser.h"
#include "shared_model_cache.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace
{
    struct SLifecycleProbe
    {
        int m_DestroyCalls = 0;
        int m_EventHits = 0;
        int m_UpdatesAfterDestroy = 0;
        bool m_TargetHiddenAfterDestroy = false;
        size_t m_EntityCountDuringFrame = 0;
        std::string m_SelfNameAfterDestroy;
        int m_CreateCalls = 0;
        int m_StartCalls = 0;
        int m_TimerHits = 0;
    };

    SLifecycleProbe g_Probe;

    class CEventListenerScript : public IScript
    {
    public:
        void OnStart() override
        {
            EventBus::Subscribe("Ping",
                                [](const std::string&)
                                {
                                    ++g_Probe.m_EventHits;
                                });
        }

        void OnDestroy() override
        {
            ++g_Probe.m_DestroyCalls;
        }
    };

    class CTargetDestroyerScript : public IScript
    {
    public:
        bool m_Done = false;

        void OnUpdate(float) override
        {
            if (m_Done)
            {
                return;
            }
            m_Done = true;
            Scene::Destroy(Scene::FindEntityByName("Target"));
            g_Probe.m_TargetHiddenAfterDestroy = Scene::FindEntityByName("Target") == nullptr;
            CScene* pScene = quark::script::CScriptEngine::Get().GetActiveScene();
            g_Probe.m_EntityCountDuringFrame = pScene ? pScene->m_vEntities.size() : 0;
        }
    };

    class CSelfDestroyScript : public IScript
    {
    public:
        bool m_Destroyed = false;

        void OnUpdate(float) override
        {
            if (m_Destroyed)
            {
                ++g_Probe.m_UpdatesAfterDestroy;
                return;
            }
            m_Destroyed = true;
            Scene::Destroy(m_Entity);
            g_Probe.m_SelfNameAfterDestroy = m_Entity->GetName();
        }

        void OnDestroy() override
        {
            ++g_Probe.m_DestroyCalls;
        }
    };

    class CCountingScript : public IScript
    {
    public:
        void OnCreate() override
        {
            ++g_Probe.m_CreateCalls;
        }

        void OnStart() override
        {
            ++g_Probe.m_StartCalls;
        }
    };

    int g_LoggedLine = 0;

    class CConsoleUserScript : public IScript
    {
    public:
        int m_Hits = 0;
        std::vector<std::string> m_vLastArgs;

        void OnStart() override
        {
            Console::RegisterVariable("god_mode", "0", "No damage");
            Console::RegisterCommand(
                "hit",
                [this](const std::vector<std::string>& vArgs)
                {
                    ++m_Hits;
                    m_vLastArgs = vArgs;
                    Console::Print("hit " + std::to_string(m_Hits));
                },
                "Counts hits");
        }
    };

    class CLoggingScript : public IScript
    {
    public:
        void OnUpdate(float) override
        {
            g_LoggedLine = __LINE__ + 1;
            Debug::LogWarning("probe warning");
        }
    };

    class CSpawnOnCreateScript : public IScript
    {
    public:
        void OnCreate() override
        {
            Scene::Instantiate(Scene::FindEntityByName("Template"));
        }
    };

    class CNoisyScript : public IScript
    {
    public:
        void OnStart() override
        {
            InvokeRepeating(0.0f, 0.001f,
                            []()
                            {
                                ++g_Probe.m_TimerHits;
                            });
            EventBus::Subscribe("Ping",
                                [](const std::string&)
                                {
                                    ++g_Probe.m_EventHits;
                                });
        }
    };

    class CKillNoisyScript : public IScript
    {
    public:
        void OnUpdate(float) override
        {
            Scene::Destroy(Scene::FindEntityByName("Noisy"));
            EventBus::Emit("Ping");
        }
    };

    class CUnlistedFieldScript : public IScript
    {
    public:
        float m_Speed = 1.0f;
    };

    class CPointerFirstScript : public IScript
    {
    public:
        CScriptEntity* m_pTarget = nullptr;
        std::string m_Title = "Default";
    };

    class CListedFieldScript : public IScript
    {
    public:
        float m_Speed = 1.0f;

        QUARK_PROPERTIES(QUARK_FIELD(m_Speed))
    };

    template <typename TScript> void RegisterScript(const char* pName)
    {
        quark::script::CScriptRegistry::Get().Register(
            pName,
            []() -> IScript*
            {
                return new TScript();
            },
            [](IScript* p)
            {
                delete p;
            });
    }

    CEntity& AddNamedEntity(CScene& scene, const std::string& name, const char* pScriptName = nullptr)
    {
        CEntity entity(static_cast<int>(scene.m_vEntities.size()));
        entity.m_Name = name;
        if (pScriptName)
        {
            auto pScriptComp = std::make_shared<CScriptComponent>();
            pScriptComp->m_ScriptName = pScriptName;
            entity.GetComponents()->AddComponent(pScriptComp);
        }
        scene.m_vEntities.push_back(std::move(entity));
        return scene.m_vEntities.back();
    }

    void AddFloatField(CEntity& entity, const std::string& fieldName, float value)
    {
        quark::script::SScriptField field;
        field.m_Name = fieldName;
        field.m_Type = quark::script::EScriptFieldType::FLOAT;
        field.m_FloatValue = value;
        entity.GetScriptComponent()->m_vFields.push_back(field);
    }

    Model MakeTriangleModel()
    {
        Model model;
        model.meshCount = 1;
        model.meshes = new Mesh[1];
        model.meshes[0].vertexCount = 3;
        model.meshes[0].triangleCount = 1;
        model.meshes[0].vertices = new float[9]{ 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
        model.materialCount = 1;
        model.materials = new Material[1];
        model.materials[0].maps = new MaterialMap[MATERIAL_MAP_BRDF + 1];
        model.meshMaterial = new int[1]{ 0 };
        return model;
    }

    size_t CountLogsContaining(const std::string& text)
    {
        size_t count = 0;
        for (const quark::script::SScriptLogEntry& entry : quark::script::CScriptEngine::Get().GetLog().GetEntries())
        {
            if (entry.m_Message.find(text) != std::string::npos)
            {
                ++count;
            }
        }
        return count;
    }
} // anonymous

TEST(ScriptLifecycle, EventSubscriptionsAreRemovedWithTheirScript)
{
    g_Probe = {};
    RegisterScript<CEventListenerScript>("CEventListenerScript");

    CScene scene;
    AddNamedEntity(scene, "Listener", "CEventListenerScript");
    AddNamedEntity(scene, "Other");

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    const std::uint64_t externalId = EventBus::Subscribe("Ping",
                                                         [](const std::string&)
                                                         {
                                                         });
    CHECK(engine.GetEvents().GetSubscriptionCount() == 2);

    EventBus::Emit("Ping");
    CHECK(g_Probe.m_EventHits == 1);

    Scene::Destroy(Scene::FindEntityByName("Listener"));
    CHECK(g_Probe.m_DestroyCalls == 1);
    CHECK(scene.m_vEntities.size() == 1);
    CHECK(engine.GetEvents().GetSubscriptionCount() == 1);

    EventBus::Emit("Ping");
    CHECK(g_Probe.m_EventHits == 1);

    EventBus::Unsubscribe(externalId);
    CHECK(engine.GetEvents().GetSubscriptionCount() == 0);
    engine.StopPlay(scene);
}

TEST(ScriptLifecycle, EmitToleratesUnsubscribeInsideCallback)
{
    CScene scene;
    AddNamedEntity(scene, "Holder");

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");

    int firstHits = 0;
    int secondHits = 0;
    std::uint64_t secondId = 0;
    const std::uint64_t firstId = EventBus::Subscribe("Tick",
                                                      [&](const std::string&)
                                                      {
                                                          ++firstHits;
                                                          EventBus::Unsubscribe(secondId);
                                                      });
    secondId = EventBus::Subscribe("Tick",
                                   [&](const std::string&)
                                   {
                                       ++secondHits;
                                   });

    EventBus::Emit("Tick");
    CHECK(firstHits == 1);
    CHECK(secondHits == 0);
    CHECK(engine.GetEvents().GetSubscriptionCount() == 1);

    EventBus::Unsubscribe(firstId);
    CHECK(engine.GetEvents().GetSubscriptionCount() == 0);
    engine.StopPlay(scene);
}

TEST(ScriptLifecycle, DestroyDuringUpdateIsDeferredToEndOfFrame)
{
    g_Probe = {};
    RegisterScript<CTargetDestroyerScript>("CTargetDestroyerScript");
    RegisterScript<CEventListenerScript>("CEventListenerScript");

    CScene scene;
    AddNamedEntity(scene, "Destroyer", "CTargetDestroyerScript");
    CEntity& target = AddNamedEntity(scene, "Target", "CEventListenerScript");
    AddNamedEntity(scene, "TargetChild").m_ParentId = target.m_Id;
    AddNamedEntity(scene, "Survivor", "CEventListenerScript");
    AddNamedEntity(scene, "Plain");

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");

    CScriptEntity* pSurvivor = Scene::FindEntityByName("Survivor");
    CScriptEntity* pPlain = Scene::FindEntityByName("Plain");
    CHECK(pSurvivor != nullptr && pPlain != nullptr);

    engine.UpdatePlay(scene, 0.016f);
    CHECK(g_Probe.m_TargetHiddenAfterDestroy);
    CHECK(g_Probe.m_EntityCountDuringFrame == 5);
    CHECK(g_Probe.m_DestroyCalls == 1);
    CHECK(scene.m_vEntities.size() == 3);
    CHECK(Scene::FindEntityByName("TargetChild") == nullptr);

    CHECK(pSurvivor->GetName() == "Survivor");
    CHECK(pSurvivor->GetId() == 1);
    CHECK(pPlain->GetName() == "Plain");
    CHECK(pPlain->GetId() == 2);
    CHECK(Scene::FindEntityByName("Survivor") == pSurvivor);
    CHECK(Scene::FindEntityByName("Plain") == pPlain);

    EventBus::Emit("Ping");
    CHECK(g_Probe.m_EventHits == 1);
    engine.StopPlay(scene);
}

TEST(ScriptLifecycle, SelfDestroyKeepsEntityUsableUntilFrameEnds)
{
    g_Probe = {};
    RegisterScript<CSelfDestroyScript>("CSelfDestroyScript");

    CScene scene;
    AddNamedEntity(scene, "Bomb", "CSelfDestroyScript");
    AddNamedEntity(scene, "Floor");

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    engine.UpdatePlay(scene, 0.016f);

    CHECK(g_Probe.m_SelfNameAfterDestroy == "Bomb");
    CHECK(g_Probe.m_DestroyCalls == 1);
    CHECK(g_Probe.m_UpdatesAfterDestroy == 0);
    CHECK(scene.m_vEntities.size() == 1);
    CHECK(scene.m_vEntities[0].m_Name == "Floor");
    CHECK(scene.m_vEntities[0].m_Id == 0);

    engine.UpdatePlay(scene, 0.016f);
    CHECK(g_Probe.m_UpdatesAfterDestroy == 0);
    engine.StopPlay(scene);
}

TEST(ScriptLifecycle, WarnsAboutFieldsMissingFromQuarkProperties)
{
    RegisterScript<CUnlistedFieldScript>("CUnlistedFieldScript");
    RegisterScript<CListedFieldScript>("CListedFieldScript");

    CScene scene;
    AddFloatField(AddNamedEntity(scene, "A", "CUnlistedFieldScript"), "m_Speed", 3.0f);
    AddFloatField(AddNamedEntity(scene, "B", "CUnlistedFieldScript"), "m_Speed", 4.0f);
    AddFloatField(AddNamedEntity(scene, "C", "CListedFieldScript"), "m_Speed", 5.0f);

    auto& engine = quark::script::CScriptEngine::Get();
    engine.GetLog().Clear();
    engine.StartPlay(scene, "");

    CHECK(CountLogsContaining("Field 'm_Speed' of 'CUnlistedFieldScript' is not listed in QUARK_PROPERTIES") == 1);
    CHECK(CountLogsContaining("'CListedFieldScript'") == 0);

    CListedFieldScript* pListed = Scene::FindEntityByName("C")->GetScript<CListedFieldScript>();
    CHECK(pListed != nullptr && pListed->m_Speed == 5.0f);
    engine.StopPlay(scene);
}

TEST(ScriptLifecycle, KeepsMemoryOfUnlistedFieldsIntact)
{
    RegisterScript<CPointerFirstScript>("CPointerFirstScript");
    CScene scene;
    CEntity& entity = AddNamedEntity(scene, "A", "CPointerFirstScript");
    quark::script::SScriptField title;
    title.m_Name = "m_Title";
    title.m_Type = quark::script::EScriptFieldType::STRING;
    title.m_StringValue = "Changed";
    entity.GetScriptComponent()->m_vFields.push_back(title);

    auto& engine = quark::script::CScriptEngine::Get();
    engine.GetLog().Clear();
    engine.StartPlay(scene, "");
    CPointerFirstScript* pScript = Scene::FindEntityByName("A")->GetScript<CPointerFirstScript>();
    CHECK(pScript != nullptr && pScript->m_pTarget == nullptr && pScript->m_Title == "Default");
    CHECK(CountLogsContaining("its inspector value was not applied") == 1);

    const quark::script::FScriptFieldSetter pfnSetField = [](IScript* pTarget, const char* pField, const void* pValue)
    {
        CPointerFirstScript& target = *static_cast<CPointerFirstScript*>(pTarget);
        return std::string(pField) == "m_Title" &&
            quark::script::detail::AssignField(target.m_Title, *static_cast<const std::string*>(pValue));
    };
    CScriptComponent* pComponent = scene.m_vEntities[0].GetScriptComponent();
    CHECK(pComponent->ApplyFieldsToInstance(pfnSetField).empty());
    CHECK(pScript != nullptr && pScript->m_pTarget == nullptr && pScript->m_Title == "Changed");
    engine.StopPlay(scene);
}

TEST(ScriptLifecycle, HeaderParserReadsOnlyPublicMembers)
{
    const std::filesystem::path directory = std::filesystem::temp_directory_path() / "quark_field_accessors";
    std::filesystem::create_directories(directory);
    {
        std::ofstream header(directory / "Walker.hpp");
        header << "#pragma once\n#include \"QuarkEngine/SDK.h\"\nclass Walker : public IScript\n{\npublic:\n"
                  "    enum class EMode { WALK, RUN };\n    Walker() : m_Power{ 2.0f }, m_Count(1)\n    {\n"
                  "        Vec3 local;\n    }\n    void OnUpdate(float deltaTime) override\n    {\n"
                  "        Vec3 rotation;\n        if (deltaTime > 0.0f)\n        {\n            float step = 1.0f;\n"
                  "        }\n    }\n    QUARK_PROPERTIES(QUARK_FIELD(m_Speed))\n    float m_Speed = 4.0f;\n"
                  "    float m_Power{ 3.5f };\n    int m_Count = 7;\n    std::string m_Text = \"a;{b\";\n"
                  "    float m_aValues[3];\nprivate:\n    float m_Hidden = 1.0f;\n};\n";
        std::ofstream source(directory / "Walker.cpp");
        source << "#include \"Walker.hpp\"\nREGISTER_SCRIPT(Walker);\n";
    }
    quark::script::SParsedScriptInfo info;
    CHECK(quark::script::CScriptHeaderParser::ParseHeader((directory / "Walker.hpp").string(), info));
    CHECK(info.m_vFields.size() == 4);
    if (info.m_vFields.size() == 4)
    {
        CHECK(info.m_vFields[0].m_Name == "m_Speed" && info.m_vFields[0].m_FloatValue == 4.0f);
        CHECK(info.m_vFields[1].m_Name == "m_Power" && info.m_vFields[1].m_FloatValue == 3.5f);
        CHECK(info.m_vFields[2].m_Name == "m_Count" && info.m_vFields[2].m_IntValue == 7);
        CHECK(info.m_vFields[3].m_Name == "m_Text" && info.m_vFields[3].m_StringValue == "a;{b");
    }
    CHECK(info.m_vUnlistedFields == std::vector<std::string>({ "m_Power", "m_Count", "m_Text" }));

    std::vector<std::filesystem::path> vSources = { directory / "Walker.cpp" };
    quark::script::CScriptFieldAccessors::Write(directory.string(), directory, vSources);
    CHECK(vSources.size() == 1 && vSources[0].filename() == "script_fields_0.cpp");
    {
        std::ifstream wrapper(vSources[0]);
        const std::string code((std::istreambuf_iterator<char>(wrapper)), std::istreambuf_iterator<char>());
        CHECK(code.find("Walker.cpp\"") != std::string::npos);
        CHECK(code.find("SetField_Walker") != std::string::npos);
        CHECK(code.find("script.m_Power") != std::string::npos);
        CHECK(code.find("SaveFields_Walker") != std::string::npos);
        CHECK(code.find("LoadField(data, \"m_Power\", script.m_Power)") != std::string::npos);
        CHECK(code.find("script.m_Speed") == std::string::npos);
    }
    std::error_code error;
    std::filesystem::remove_all(directory, error);
}

TEST(ScriptLifecycle, InstantiateFromOnCreateDuringStartPlay)
{
    g_Probe = {};
    RegisterScript<CSpawnOnCreateScript>("CSpawnOnCreateScript");
    RegisterScript<CCountingScript>("CCountingScript");

    CScene scene;
    AddNamedEntity(scene, "Spawner", "CSpawnOnCreateScript");
    AddNamedEntity(scene, "Template", "CCountingScript");
    scene.m_vEntities.shrink_to_fit();

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");

    CHECK(scene.m_vEntities.size() == 3);
    CHECK(g_Probe.m_CreateCalls == 2);
    CHECK(g_Probe.m_StartCalls == 2);
    CHECK(Scene::FindEntityByName("Template") != nullptr);
    CHECK(Scene::FindEntityByName("Template")->GetName() == "Template");
    engine.StopPlay(scene);
}

TEST(ScriptLifecycle, PendingScriptsGetNoTimersOrEvents)
{
    g_Probe = {};
    RegisterScript<CKillNoisyScript>("CKillNoisyScript");
    RegisterScript<CNoisyScript>("CNoisyScript");

    CScene scene;
    AddNamedEntity(scene, "Killer", "CKillNoisyScript");
    AddNamedEntity(scene, "Noisy", "CNoisyScript");

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    engine.UpdatePlay(scene, 0.016f);

    CHECK(g_Probe.m_TimerHits == 0);
    CHECK(g_Probe.m_EventHits == 0);
    CHECK(scene.m_vEntities.size() == 1);
    CHECK(engine.GetEvents().GetSubscriptionCount() == 0);
    engine.StopPlay(scene);
}

TEST(ScriptLifecycle, DestroyReleasesOwnedMeshModel)
{
    int generatedCount = 0;
    CModelAsset asset;
    asset.m_Name = "script_lifecycle_destroy_mesh";
    asset.m_IsProcedural = true;
    asset.pfnGenerator = [&generatedCount](int)
    {
        ++generatedCount;
        return MakeTriangleModel();
    };

    Model anchor;
    CHECK(CSharedModelCache::Acquire(asset, 1, anchor));

    auto pMesh = std::make_shared<CMeshComponent>();
    CHECK(CSharedModelCache::Acquire(asset, 1, pMesh->m_Model));
    pMesh->m_OwnsModelInstance = true;
    CHECK(generatedCount == 1);
    CHECK(pMesh->m_Model.meshes == anchor.meshes);

    CScene scene;
    CEntity& crate = AddNamedEntity(scene, "Crate");
    crate.GetComponents()->RemoveComponent(1);
    crate.GetComponents()->AddComponent(pMesh);
    CHECK(crate.GetMeshComponent() == pMesh.get());
    AddNamedEntity(scene, "Floor");

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    Scene::Destroy(Scene::FindEntityByName("Crate"));
    CHECK(scene.m_vEntities.size() == 1);
    CHECK(pMesh->m_Model.meshes == nullptr);
    CHECK(!pMesh->m_OwnsModelInstance);
    engine.StopPlay(scene);
}

TEST(ScriptLifecycle, ProjectScanSkipsBuildDirectories)
{
    namespace fs = std::filesystem;
    const fs::path project = fs::temp_directory_path() / "quark_script_scan_test";
    std::error_code ec;
    fs::remove_all(project, ec);
    auto writeScript = [](const fs::path& path, const std::string& className)
    {
        fs::create_directories(path.parent_path());
        std::ofstream(path) << "class " << className << " : public IScript\n{\npublic:\n    int value = 1;\n};\n";
    };
    writeScript(project / "resources" / "Player.hpp", "Player");
    writeScript(project / ".script_build" / "devkit" / "Leaked.hpp", "Leaked");
    writeScript(project / "Build" / "Exported.hpp", "Exported");

    const auto vScripts = quark::script::CScriptHeaderParser::ScanProjectScripts(project.string());
    fs::remove_all(project, ec);

    CHECK(vScripts.size() == 1);
    CHECK(!vScripts.empty() && vScripts[0].m_ClassName == "Player");
}

TEST(ScriptLifecycle, LogEntriesCarrySourceAndScriptContext)
{
    RegisterScript<CLoggingScript>("CLoggingScript");

    CScene scene;
    AddNamedEntity(scene, "Logger", "CLoggingScript");

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    engine.GetLog().Clear();
    engine.UpdatePlay(scene, 0.016f);
    engine.StopPlay(scene);

    std::vector<quark::script::SScriptLogEntry> vLogs;
    engine.GetLog().CopyAfter(0, vLogs);
    const quark::script::SScriptLogEntry* pEntry = nullptr;
    for (const quark::script::SScriptLogEntry& entry : vLogs)
    {
        if (entry.m_Message == "probe warning")
        {
            pEntry = &entry;
        }
    }
    CHECK(pEntry != nullptr);
    if (pEntry)
    {
        CHECK(pEntry->m_Level == quark::script::EScriptLogLevel::WARNING);
        CHECK(pEntry->m_SourceLine == g_LoggedLine);
        CHECK(pEntry->m_SourceFile.find("test_script_lifecycle.cpp") != std::string::npos);
        CHECK(pEntry->m_EntityName == "Logger");
        CHECK(pEntry->m_ScriptName == "CLoggingScript");
        CHECK(pEntry->m_Callback == "OnUpdate");
        CHECK(pEntry->m_Id > 0);
    }
}

TEST(ScriptLifecycle, LogLimitKeepsNewestEntriesAndIds)
{
    auto& engine = quark::script::CScriptEngine::Get();
    const size_t previousLimit = engine.GetLog().GetLimit();
    engine.GetLog().Clear();
    engine.GetLog().SetLimit(3);
    for (int i = 0; i < 5; ++i)
    {
        engine.LogMessage(quark::script::EScriptLogLevel::INFO, "entry " + std::to_string(i), false);
    }

    const std::vector<quark::script::SScriptLogEntry> vLogs = engine.GetLog().GetEntries();
    CHECK(vLogs.size() == 3);
    CHECK(!vLogs.empty() && vLogs.front().m_Message == "entry 2");
    CHECK(vLogs.size() == 3 && vLogs[1].m_Id == vLogs[0].m_Id + 1 && vLogs[2].m_Id == vLogs[1].m_Id + 1);

    std::vector<quark::script::SScriptLogEntry> vNewer;
    const std::uint64_t epoch = engine.GetLog().CopyAfter(vLogs.empty() ? 0 : vLogs[1].m_Id, vNewer);
    CHECK(vNewer.size() == 1 && vNewer[0].m_Message == "entry 4");

    engine.GetLog().Clear();
    vNewer.clear();
    CHECK(engine.GetLog().CopyAfter(0, vNewer) != epoch);
    CHECK(vNewer.empty());
    engine.GetLog().SetLimit(previousLimit);
}

TEST(ScriptLifecycle, ConsoleTokenizesAndHandlesVariables)
{
    quark::CConsoleCommands& console = quark::CConsoleCommands::Get();
    std::vector<std::string> vOutput;
    console.SetOutput(
        [&vOutput](const std::string& text)
        {
            vOutput.push_back(text);
        });

    const quark::TConsoleArgs vTokens = quark::CConsoleCommands::Tokenize("say  \"hello world\" \"\" x");
    CHECK(vTokens.size() == 4);
    CHECK(vTokens.size() == 4 && vTokens[1] == "hello world" && vTokens[2].empty() && vTokens[3] == "x");

    CHECK(console.RegisterVariable("Test_Speed", "1.5", "Speed", true));
    CHECK(!console.RegisterCommand("test_speed", "clash",
                                   [](const quark::TConsoleArgs&)
                                   {
                                   }));
    CHECK(console.Execute("TEST_SPEED 4"));
    CHECK(console.FindVariable("test_speed") && console.FindVariable("test_speed")->m_Value == "4");
    CHECK(!vOutput.empty() && vOutput.back() == "test_speed = \"4\"");

    CHECK(!console.Execute("no_such_command"));
    CHECK(console.Execute("echo a  b"));
    CHECK(!vOutput.empty() && vOutput.back() == "a b");

    const std::vector<std::string> vMatches = console.Complete("ec");
    CHECK(vMatches.size() == 1 && vMatches[0] == "echo");

    console.RemoveScriptEntries();
    CHECK(console.FindVariable("test_speed") == nullptr);
    CHECK(console.FindCommand("help") != nullptr);
    console.SetOutput(nullptr);
}

TEST(ScriptLifecycle, ScriptConsoleCommandsFollowTheirScript)
{
    RegisterScript<CConsoleUserScript>("CConsoleUserScript");

    CScene scene;
    AddNamedEntity(scene, "User", "CConsoleUserScript");

    auto& engine = quark::script::CScriptEngine::Get();
    std::vector<std::string> vOutput;
    quark::CConsoleCommands::Get().SetOutput(
        [&vOutput](const std::string& text)
        {
            vOutput.push_back(text);
        });
    engine.StartPlay(scene, "");

    CConsoleUserScript* pScript = Scene::FindEntityByName("User")->GetScript<CConsoleUserScript>();
    CHECK(pScript != nullptr);
    CHECK(Console::Execute("hit \"two words\" 3"));
    CHECK(pScript && pScript->m_Hits == 1);
    CHECK(pScript && pScript->m_vLastArgs.size() == 2 && pScript->m_vLastArgs[0] == "two words");
    CHECK(!vOutput.empty() && vOutput.back() == "hit 1");

    CHECK(!Console::GetBool("god_mode", true));
    CHECK(Console::SetVariable("god_mode", "on"));
    CHECK(Console::GetBool("god_mode"));
    CHECK(Console::SetVariable("god_mode", "2.5"));
    CHECK(Console::GetFloat("god_mode") == 2.5f);
    CHECK(Console::GetInt("god_mode", 7) == 7);
    CHECK(Console::GetVariable("missing", "fallback") == "fallback");

    Scene::Destroy(Scene::FindEntityByName("User"));
    engine.UpdatePlay(scene, 0.016f);
    CHECK(quark::CConsoleCommands::Get().FindCommand("hit") == nullptr);
    CHECK(quark::CConsoleCommands::Get().FindVariable("god_mode") != nullptr);

    engine.StopPlay(scene);
    CHECK(quark::CConsoleCommands::Get().FindVariable("god_mode") == nullptr);
    quark::CConsoleCommands::Get().SetOutput(nullptr);
}
