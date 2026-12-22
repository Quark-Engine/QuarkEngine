#include "test_harness.h"

#include "QuarkEngine/SDK.h"
#include "engine/scene_document.h"
#include "engine/transform.h"
#include "entity.h"
#include "scene.h"
#include "scripting/script_engine.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace
{
    namespace fs = std::filesystem;

    constexpr float STEP = 0.1f;

    struct SDamageEvent
    {
        int m_Amount = 0;
        std::string m_Source;
    };

    int g_StartedCount = 0;
    int g_DestroyedCount = 0;

    class CSdkCountingScript : public IScript
    {
    public:
        void OnStart() override
        {
            ++g_StartedCount;
        }

        void OnDestroy() override
        {
            ++g_DestroyedCount;
        }
    };

    class CThrowingScript : public IScript
    {
    public:
        int m_Updates = 0;

        void OnUpdate(float) override
        {
            ++m_Updates;
            throw std::runtime_error("broken on purpose");
        }
    };

    class CTweenOwnerScript : public IScript
    {
    public:
        void OnStart() override
        {
            Tween(Scene::FindEntityByName("Target")).MoveBy({ 100.0f, 0.0f, 0.0f }, 10.0f).Ease(EEase::LINEAR);
        }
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

    void AddEntity(CScene& scene, const std::string& name, const char* pScriptName = nullptr, int parentId = -1)
    {
        CEntity entity(static_cast<int>(scene.m_vEntities.size()));
        entity.m_Name = name;
        entity.m_ParentId = parentId;
        if (pScriptName)
        {
            auto pScriptComp = std::make_shared<CScriptComponent>();
            pScriptComp->m_ScriptName = pScriptName;
            entity.GetComponents()->AddComponent(pScriptComp);
        }
        scene.m_vEntities.push_back(std::move(entity));
    }

    class CPlaySession
    {
    public:
        explicit CPlaySession(CScene& scene, const std::string& projectPath = "", const std::string& scenePath = "")
            : m_Scene(scene)
        {
            quark::script::CScriptEngine::Get().StartPlay(m_Scene, projectPath, nullptr, scenePath);
        }

        ~CPlaySession()
        {
            quark::script::CScriptEngine::Get().StopPlay(m_Scene);
        }

        CPlaySession(const CPlaySession&) = delete;
        CPlaySession& operator=(const CPlaySession&) = delete;

        void Step(int frameCount = 1)
        {
            for (int i = 0; i < frameCount; ++i)
            {
                quark::script::CScriptEngine::Get().UpdatePlay(m_Scene, STEP);
            }
        }

    private:
        CScene& m_Scene;
    };

    class CSceneFolder
    {
    public:
        CSceneFolder() : m_Root(fs::temp_directory_path() / "quark_script_sdk_test")
        {
            std::error_code ec;
            fs::remove_all(m_Root, ec);
            fs::create_directories(m_Root, ec);
        }

        ~CSceneFolder()
        {
            std::error_code ec;
            fs::remove_all(m_Root, ec);
        }

        CSceneFolder(const CSceneFolder&) = delete;
        CSceneFolder& operator=(const CSceneFolder&) = delete;

        std::string Save(const std::string& name, const CScene& scene) const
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

    int CountEntities(const CScene& scene, const std::string& name)
    {
        int count = 0;
        for (const CEntity& entity : scene.m_vEntities)
        {
            count += entity.m_Name == name ? 1 : 0;
        }
        return count;
    }

    int CountLogs(const std::string& text)
    {
        int count = 0;
        for (const quark::script::SScriptLogEntry& entry : quark::script::CScriptEngine::Get().GetLog().GetEntries())
        {
            count += entry.m_Message.find(text) != std::string::npos ? 1 : 0;
        }
        return count;
    }
} // anonymous

TEST(ScriptMath, QuaternionsMatchTransformRotation)
{
    const Vec3 rotation = { 25.0f, -70.0f, 40.0f };
    const Quaternion orientation = Math::Euler(rotation);
    CScene scene;
    AddEntity(scene, "Rotated");
    scene.m_vEntities[0].GetTransformComponent()->m_Rotation = rotation;
    const Mat4 world = quark::ComposeWorld(scene, 0);
    const Vec3 right = Math::Rotate(orientation, { 1.0f, 0.0f, 0.0f });
    const Vec3 up = Math::Rotate(orientation, { 0.0f, 1.0f, 0.0f });
    CHECK_NEAR(right.x, world.m[0], 1e-4);
    CHECK_NEAR(right.y, world.m[1], 1e-4);
    CHECK_NEAR(right.z, world.m[2], 1e-4);
    CHECK_NEAR(up.x, world.m[4], 1e-4);
    CHECK_NEAR(up.y, world.m[5], 1e-4);
    CHECK_NEAR(up.z, world.m[6], 1e-4);

    const Vec3 euler = Math::ToEuler(orientation);
    CHECK_NEAR(euler.x, rotation.x, 1e-2);
    CHECK_NEAR(euler.y, rotation.y, 1e-2);
    CHECK_NEAR(euler.z, rotation.z, 1e-2);

    const Vec3 direction = Vec3{ 1.0f, 2.0f, -3.0f }.normalized();
    const Vec3 looked = Math::Rotate(Math::LookRotation(direction), { 0.0f, 0.0f, -1.0f });
    CHECK_NEAR(looked.x, direction.x, 1e-4);
    CHECK_NEAR(looked.y, direction.y, 1e-4);
    CHECK_NEAR(looked.z, direction.z, 1e-4);
}

TEST(ScriptMath, InterpolationHelpers)
{
    const float value = 12.0f;
    CHECK_NEAR(Math::Clamp(value, 0, 10), 10.0f, 1e-6);
    CHECK(Math::Clamp(15, 0, 10) == 10);
    CHECK_NEAR(Math::DeltaAngle(350.0f, 10.0f), 20.0f, 1e-3);
    CHECK_NEAR(Math::LerpAngle(350.0f, 10.0f, 0.5f), 360.0f, 1e-3);
    CHECK_NEAR(Math::PingPong(3.0f, 2.0f), 1.0f, 1e-5);
    CHECK_NEAR(Math::Repeat(-1.0f, 4.0f), 3.0f, 1e-5);
    CHECK_NEAR(Math::Remap(5.0f, 0.0f, 10.0f, 100.0f, 200.0f), 150.0f, 1e-3);
    for (int i = 0; i <= static_cast<int>(EEase::IN_OUT_BOUNCE); ++i)
    {
        CHECK_NEAR(Math::Ease(static_cast<EEase>(i), 0.0f), 0.0f, 1e-3);
        CHECK_NEAR(Math::Ease(static_cast<EEase>(i), 1.0f), 1.0f, 1e-3);
    }

    float current = 0.0f;
    float velocity = 0.0f;
    for (int i = 0; i < 200; ++i)
    {
        current = Math::SmoothDamp(current, 5.0f, velocity, 0.2f, 0.02f);
    }
    CHECK_NEAR(current, 5.0f, 1e-2);
}

TEST(ScriptMath, NoiseIsSmoothAndRepeatable)
{
    float minimum = 1.0f;
    float maximum = 0.0f;
    float previous = Math::PerlinNoise(0.0f, 0.5f);
    for (int i = 1; i < 2000; ++i)
    {
        const float noise = Math::PerlinNoise(static_cast<float>(i) * 0.01f, 0.5f);
        CHECK(std::fabs(noise - previous) < 0.05f);
        minimum = std::min(minimum, noise);
        maximum = std::max(maximum, noise);
        previous = noise;
    }
    CHECK(minimum >= 0.0f && maximum <= 1.0f && maximum - minimum > 0.3f);
    CHECK(Math::PerlinNoise(3.3f, 4.4f) == Math::PerlinNoise(3.3f, 4.4f));
}

TEST(ScriptRandom, StreamsRepeatWithTheSameSeed)
{
    CRandomStream first(42);
    CRandomStream second(42);
    CRandomStream other(43);
    bool differs = false;
    for (int i = 0; i < 100; ++i)
    {
        const int value = first.Range(0, 1000);
        CHECK(value == second.Range(0, 1000));
        differs = other.Range(0, 1000) != value || differs;
        const float unit = first.Value();
        CHECK(unit >= 0.0f && unit <= 1.0f);
        CHECK(unit == second.Value());
        other.Value();
    }
    CHECK(differs);

    std::vector<int> vValues = { 1, 2, 3, 4, 5, 6 };
    std::vector<int> vCopy = vValues;
    first.Shuffle(vValues);
    second.Shuffle(vCopy);
    CHECK(vValues == vCopy);
}

TEST(ScriptSignal, DeliversTypedArgumentsAndDisconnects)
{
    CScene scene;
    AddEntity(scene, "Holder");
    CPlaySession session(scene);

    CSignal<int, std::string> signal;
    int sum = 0;
    std::string last;
    const std::uint64_t connection = signal.Connect(
        [&](int amount, const std::string& source)
        {
            sum += amount;
            last = source;
        });
    signal.Connect(
        [&](int amount, const std::string&)
        {
            sum += amount * 10;
        });
    CHECK(signal.GetListenerCount() == 2);
    signal.Emit(3, "trap");
    CHECK(sum == 33 && last == "trap");
    signal.Disconnect(connection);
    signal.Emit(1, "arrow");
    CHECK(sum == 43 && last == "trap");
    signal.Clear();
    CHECK(signal.GetListenerCount() == 0);
}

TEST(ScriptSignal, TypedEventsReachOnlyTheirType)
{
    CScene scene;
    AddEntity(scene, "Holder");
    CPlaySession session(scene);

    int amount = 0;
    int textEvents = 0;
    const std::uint64_t subscription = EventBus::Subscribe<SDamageEvent>(
        [&](const SDamageEvent& event)
        {
            amount += event.m_Amount;
        });
    EventBus::Subscribe("Damage",
                        [&](const std::string&)
                        {
                            ++textEvents;
                        });
    EventBus::Emit(SDamageEvent{ 7, "sword" });
    CHECK(amount == 7 && textEvents == 0);
    EventBus::Emit("Damage", "text");
    CHECK(amount == 7 && textEvents == 1);
    EventBus::Unsubscribe(subscription);
    EventBus::Emit(SDamageEvent{ 7, "sword" });
    CHECK(amount == 7);
}

TEST(ScriptTween, PlaysStepsInOrderAndCompletes)
{
    CScene scene;
    AddEntity(scene, "Box");
    CPlaySession session(scene);
    CScriptEntity* pBox = Scene::FindEntityByName("Box");

    int calls = 0;
    int completions = 0;
    const STweenHandle handle = Tween(pBox)
                                    .Move({ 10.0f, 0.0f, 0.0f }, 1.0f)
                                    .Ease(EEase::LINEAR)
                                    .With()
                                    .Scale(3.0f, 0.5f)
                                    .Ease(EEase::LINEAR)
                                    .Call(
                                        [&]()
                                        {
                                            ++calls;
                                        })
                                    .MoveBy({ 0.0f, 4.0f, 0.0f }, 1.0f)
                                    .Ease(EEase::LINEAR)
                                    .OnComplete(
                                        [&]()
                                        {
                                            ++completions;
                                        })
                                    .Start();
    CHECK(handle.IsActive());
    session.Step(5);
    CHECK_NEAR(pBox->GetTransform().position.x, 5.0f, 1e-3);
    CHECK_NEAR(pBox->GetTransform().scale.x, 3.0f, 1e-3);
    CHECK(calls == 0);
    session.Step(10);
    CHECK(calls == 1);
    CHECK_NEAR(pBox->GetTransform().position.x, 10.0f, 1e-3);
    CHECK_NEAR(pBox->GetTransform().position.y, 2.0f, 1e-2);
    session.Step(6);
    CHECK_NEAR(pBox->GetTransform().position.y, 4.0f, 1e-3);
    CHECK(completions == 1 && !handle.IsActive());
}

TEST(ScriptTween, LoopsRotationAndControl)
{
    CScene scene;
    AddEntity(scene, "Box");
    CPlaySession session(scene);
    CScriptEntity* pBox = Scene::FindEntityByName("Box");
    pBox->GetTransform().rotation.y = 350.0f;

    const STweenHandle yoyo =
        Tween(pBox).Move({ 1.0f, 0.0f, 0.0f }, 1.0f).Ease(EEase::LINEAR).Loops(2, ETweenLoop::YOYO).Start();
    session.Step(10);
    CHECK_NEAR(pBox->GetTransform().position.x, 1.0f, 1e-2);
    session.Step(5);
    CHECK_NEAR(pBox->GetTransform().position.x, 0.5f, 1e-2);
    session.Step(6);
    CHECK_NEAR(pBox->GetTransform().position.x, 0.0f, 1e-3);
    CHECK(!yoyo.IsActive());

    const STweenHandle turn = Tween(pBox).Rotate({ 0.0f, 10.0f, 0.0f }, 1.0f).Ease(EEase::LINEAR).Start();
    session.Step(5);
    CHECK_NEAR(pBox->GetTransform().rotation.y, 360.0f, 1e-2);
    turn.Pause();
    session.Step(5);
    CHECK_NEAR(pBox->GetTransform().rotation.y, 360.0f, 1e-2);
    turn.Complete();
    CHECK_NEAR(pBox->GetTransform().rotation.y, 370.0f, 1e-2);
    CHECK(!turn.IsActive());

    float value = 0.0f;
    const STweenHandle endless = Tween()
                                     .Value(0.0f, 1.0f, 0.4f,
                                            [&](float current)
                                            {
                                                value = current;
                                            })
                                     .Loops(-1)
                                     .Start();
    session.Step(50);
    CHECK(endless.IsActive() && value > 0.0f);
    endless.Kill();
    CHECK(!endless.IsActive());

    Tween(pBox).Scale(5.0f, 1.0f);
    Tween(pBox).Move({}, 1.0f);
    CHECK(KillTweens(pBox) == 2);
}

TEST(ScriptTween, StopsWithItsEntityAndItsOwner)
{
    RegisterScript<CTweenOwnerScript>("CTweenOwnerScript");
    CScene scene;
    AddEntity(scene, "Target");
    AddEntity(scene, "Owner", "CTweenOwnerScript");
    AddEntity(scene, "Doomed");
    CPlaySession session(scene);
    auto& tweens = quark::script::CScriptEngine::Get().GetTweens();
    Tween(Scene::FindEntityByName("Doomed")).Move({ 1.0f, 1.0f, 1.0f }, 5.0f);
    CHECK(tweens.GetCount() == 2);
    session.Step(1);
    const float moved = Scene::FindEntityByName("Target")->GetTransform().position.x;
    CHECK_NEAR(moved, 1.0f, 1e-3);
    Scene::Destroy(Scene::FindEntityByName("Doomed"));
    Scene::Destroy(Scene::FindEntityByName("Owner"));
    session.Step(2);
    CHECK(tweens.GetCount() == 0);
    CHECK_NEAR(Scene::FindEntityByName("Target")->GetTransform().position.x, moved, 1e-4);

    CHECK(!Tween(nullptr).Move({}, 1.0f).Start().IsActive());
}

TEST(ScriptErrors, ExceptionIsLoggedAndTheScriptKeepsRunning)
{
    RegisterScript<CThrowingScript>("CThrowingScript");
    CScene scene;
    AddEntity(scene, "Thrower", "CThrowingScript");
    CPlaySession session(scene);
    const int before = CountLogs("broken on purpose");
    session.Step(2);
    CHECK(CountLogs("broken on purpose") == before + 2);
    const auto* pScript = static_cast<const CThrowingScript*>(scene.m_vEntities[0].GetScriptComponent()->m_pInstance);
    CHECK(pScript->m_Updates == 2);
}

TEST(ScriptErrors, MisuseIsReportedOnce)
{
    CScene scene;
    AddEntity(scene, "Plain");
    CPlaySession session(scene);
    const int nullBefore = CountLogs("AudioSource::Play: the entity is null");
    AudioSource::Play(nullptr);
    AudioSource::Play(nullptr);
    CHECK(CountLogs("AudioSource::Play: the entity is null") == nullBefore + 1);
    const int missingBefore = CountLogs("'Plain' has no");
    AudioSource::Play(Scene::FindEntityByName("Plain"));
    AudioSource::Stop(Scene::FindEntityByName("Plain"));
    CHECK(CountLogs("'Plain' has no") == missingBefore + 1);
}

TEST(SceneManager, AdditiveScenesKeepReferencesAndUnload)
{
    RegisterScript<CSdkCountingScript>("CSdkCountingScript");
    g_StartedCount = 0;
    g_DestroyedCount = 0;
    const CSceneFolder folder;
    CScene room;
    AddEntity(room, "Room");
    AddEntity(room, "Chest", "CSdkCountingScript", 0);
    AddEntity(room, "Kept", nullptr, 0);
    auto pButton = std::make_shared<CButtonComponent>();
    pButton->m_Selectable.m_TargetGraphicId = 1;
    room.m_vEntities[2].GetComponents()->AddComponent(pButton);
    folder.Save("room.json", room);

    CScene scene;
    AddEntity(scene, "First");
    AddEntity(scene, "Player");
    const std::string mainPath = folder.Save("main.json", scene);
    CPlaySession session(scene, folder.GetRoot(), mainPath);

    CHECK(SceneManager::LoadSceneAdditive("room.json"));
    CHECK(scene.m_vEntities.size() == 5);
    CHECK(g_StartedCount == 1);
    CHECK(scene.m_vEntities[3].m_ParentId == 2 && scene.m_vEntities[3].m_Id == 3);
    CHECK(scene.m_vEntities[4].GetButtonComponent()->m_Selectable.m_TargetGraphicId == 3);
    const std::vector<std::string> vExpected = { "main.json", "room.json" };
    CHECK(SceneManager::GetLoadedScenes() == vExpected);
    CHECK(SceneManager::GetActiveSceneName() == "main");

    Scene::Destroy(Scene::FindEntityByName("First"));
    CHECK(scene.m_vEntities[3].GetButtonComponent()->m_Selectable.m_TargetGraphicId == 2);

    SceneManager::DontDestroyOnLoad(Scene::FindEntityByName("Kept"));
    CHECK(SceneManager::UnloadScene("room.json"));
    CHECK(g_DestroyedCount == 1);
    CHECK(CountEntities(scene, "Room") == 0 && CountEntities(scene, "Chest") == 0);
    CHECK(CountEntities(scene, "Player") == 1 && CountEntities(scene, "Kept") == 1);
    CHECK(SceneManager::GetLoadedScenes().size() == 1);
    CHECK(!SceneManager::UnloadScene("room.json"));
}

TEST(SceneManager, AsyncLoadReportsProgressAndWaitsForActivation)
{
    RegisterScript<CSdkCountingScript>("CSdkCountingScript");
    g_StartedCount = 0;
    const CSceneFolder folder;
    CScene level;
    for (int i = 0; i < 50; ++i)
    {
        AddEntity(level, "Item" + std::to_string(i), i == 0 ? "CSdkCountingScript" : nullptr);
    }
    folder.Save("level.json", level);
    {
        std::ofstream broken(folder.GetRoot() + "/broken.json");
        broken << "{ \"entities\": [";
    }

    CScene scene;
    AddEntity(scene, "Player");
    const std::string mainPath = folder.Save("main.json", scene);
    CPlaySession session(scene, folder.GetRoot(), mainPath);

    const auto waitWhileLoading = [&](const SSceneLoadOperation& operation)
    {
        for (int i = 0; i < 500 && operation.GetState() == ESceneLoadState::LOADING; ++i)
        {
            session.Step();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    };

    const SSceneLoadOperation load = SceneManager::LoadSceneAsync("level.json");
    load.SetActivationAllowed(false);
    CHECK(!load.IsDone());
    waitWhileLoading(load);
    CHECK(load.GetState() == ESceneLoadState::READY);
    CHECK_NEAR(load.GetProgress(), 1.0f, 1e-5);
    CHECK(CountEntities(scene, "Player") == 1 && g_StartedCount == 0);
    load.SetActivationAllowed(true);
    session.Step();
    CHECK(load.IsDone() && load.GetState() == ESceneLoadState::DONE);
    CHECK(CountEntities(scene, "Player") == 0 && scene.m_vEntities.size() == 50 && g_StartedCount == 1);
    CHECK(SceneManager::GetActiveSceneName() == "level");

    const SSceneLoadOperation added = SceneManager::LoadSceneAsync("main.json", ESceneLoadMode::ADDITIVE);
    waitWhileLoading(added);
    CHECK(added.GetState() == ESceneLoadState::DONE && scene.m_vEntities.size() == 51);

    const SSceneLoadOperation broken = SceneManager::LoadSceneAsync("broken.json");
    waitWhileLoading(broken);
    CHECK(broken.IsDone() && broken.GetState() == ESceneLoadState::FAILED);
    CHECK(SceneManager::LoadSceneAsync("missing.json").IsDone());
    CHECK(scene.m_vEntities.size() == 51);
}
