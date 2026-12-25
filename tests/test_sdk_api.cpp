#include "test_harness.h"

#include "QuarkEngine/SDK.h"
#include "component.h"
#include "entity.h"
#include "scene.h"
#include "engine/scene_document.h"
#include "scripting/player_prefs.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace
{
    int g_ListenerHits = 0;

    class CClickListenerScript : public IScript
    {
    public:
        void OnStart() override
        {
            UI::AddClickListener(Scene::FindEntityByName("Button"),
                                 []()
                                 {
                                     ++g_ListenerHits;
                                 });
        }
    };

    class CPrefabSpawnerScript : public IScript
    {
    public:
        SPrefabRef m_EnemyPrefab;
        SAssetRef m_Icon;

        QUARK_PROPERTIES(QUARK_FIELD(m_EnemyPrefab), QUARK_FIELD(m_Icon))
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

    template <typename TComponent> TComponent& AddComponent(CEntity& entity)
    {
        auto pComponent = std::make_shared<TComponent>();
        entity.GetComponents()->AddComponent(pComponent);
        return *pComponent;
    }

    bool Near(float a, float b, float epsilon = 1e-3f)
    {
        return std::fabs(a - b) <= epsilon;
    }

    bool Near(const Vec3& a, const Vec3& b, float epsilon = 1e-3f)
    {
        return Near(a.x, b.x, epsilon) && Near(a.y, b.y, epsilon) && Near(a.z, b.z, epsilon);
    }

    std::vector<std::string> g_vCoroutineLog;
    bool g_CoroutineLocalDestroyed = false;

    struct SDestroyFlag
    {
        ~SDestroyFlag()
        {
            g_CoroutineLocalDestroyed = true;
        }
    };

    class CCoroutineScript : public IScript
    {
    public:
        static CCoroutineScript* s_pInstance;
        SCoroutineHandle m_Counter;
        SCoroutineHandle m_Ticker;
        bool m_Open = false;
        int m_Ticks = 0;

        CCoroutine Count()
        {
            for (int i = 0; i < 3; ++i)
            {
                g_vCoroutineLog.push_back("count" + std::to_string(i));
                co_await WaitForSeconds(0.15f);
            }
            g_vCoroutineLog.push_back("count-done");
        }

        CCoroutine Inner()
        {
            g_vCoroutineLog.push_back("inner-start");
            co_await WaitForNextFrame();
            g_vCoroutineLog.push_back("inner-end");
        }

        CCoroutine Outer()
        {
            g_vCoroutineLog.push_back("outer-start");
            co_await Inner();
            g_vCoroutineLog.push_back("outer-after-inner");
            co_await WaitUntil(
                [this]()
                {
                    return m_Open;
                });
            g_vCoroutineLog.push_back("opened");
        }

        CCoroutine Instant()
        {
            g_vCoroutineLog.push_back("instant");
            co_return;
        }

        CCoroutine Tick()
        {
            SDestroyFlag flag;
            while (true)
            {
                ++m_Ticks;
                co_await WaitForNextFrame();
            }
        }

        CCoroutine Realtime()
        {
            co_await WaitForSecondsRealtime(0.05f);
            g_vCoroutineLog.push_back("realtime");
        }

        void OnStart() override
        {
            s_pInstance = this;
            m_Counter = StartCoroutine(Count());
            StartCoroutine(Outer());
            const SCoroutineHandle instant = StartCoroutine(Instant());
            g_vCoroutineLog.push_back(instant.IsRunning() ? "instant-running" : "instant-finished");
            m_Ticker = StartCoroutine(Tick());
            Invoke(10.0f,
                   []()
                   {
                       g_vCoroutineLog.push_back("invoke");
                   });
        }
    };

    CCoroutineScript* CCoroutineScript::s_pInstance = nullptr;

    bool LogContains(const std::string& entry)
    {
        return std::find(g_vCoroutineLog.begin(), g_vCoroutineLog.end(), entry) != g_vCoroutineLog.end();
    }

    std::filesystem::path MakeTempDirectory(const std::string& name)
    {
        const std::filesystem::path path = std::filesystem::temp_directory_path() / ("quark_tests_" + name);
        std::error_code error;
        std::filesystem::remove_all(path, error);
        std::filesystem::create_directories(path, error);
        return path;
    }
} // anonymous

TEST(SdkApi, RandomStaysInRangeAndRepeatsWithSeed)
{
    Random::InitState(1234u);
    std::vector<float> vFirst;
    for (int i = 0; i < 16; ++i)
    {
        vFirst.push_back(Random::Value());
    }
    Random::InitState(1234u);
    for (int i = 0; i < 16; ++i)
    {
        CHECK(Random::Value() == vFirst[static_cast<size_t>(i)]);
    }

    for (int i = 0; i < 2000; ++i)
    {
        const float value = Random::Value();
        CHECK(value >= 0.0f && value <= 1.0f);
        const float ranged = Random::Range(-3.0f, 5.0f);
        CHECK(ranged >= -3.0f && ranged <= 5.0f);
        const float swapped = Random::Range(5.0f, -3.0f);
        CHECK(swapped >= -3.0f && swapped <= 5.0f);
        const int index = Random::Range(2, 6);
        CHECK(index >= 2 && index < 6);
        CHECK(Random::InsideUnitSphere().length() <= 1.0001f);
        CHECK(Near(Random::OnUnitSphere().length(), 1.0f));
        const Vec2 circle = Random::InsideUnitCircle();
        CHECK(circle.x * circle.x + circle.y * circle.y <= 1.0002f);
    }
    CHECK(Random::Range(4, 4) == 4);
    CHECK(Random::Range(7, 3) == 7);
}

TEST(SdkApi, EntityTagsCanBeListedAndRemoved)
{
    CScene scene;
    CEntity& raw = AddNamedEntity(scene, "Tagged");
    CScriptEntity entity;
    entity.SetRawEntity(&raw);

    entity.AddTag("Enemy");
    entity.AddTag("Boss");
    CHECK(entity.GetTags() == std::vector<std::string>({ "Enemy", "Boss" }));

    entity.RemoveTag("Enemy");
    entity.RemoveTag("Missing");
    CHECK(!entity.HasTag("Enemy"));
    CHECK(entity.GetTags() == std::vector<std::string>({ "Boss" }));

    CScriptEntity empty;
    empty.RemoveTag("Boss");
    CHECK(empty.GetTags().empty());
}

TEST(SdkApi, ClickListenersFollowButtonsAndOwners)
{
    g_ListenerHits = 0;
    RegisterScript<CClickListenerScript>("CClickListenerScript");

    CScene scene;
    AddNamedEntity(scene, "First");
    AddComponent<CButtonComponent>(AddNamedEntity(scene, "Button"));
    AddNamedEntity(scene, "Owner", "CClickListenerScript");
    AddNamedEntity(scene, "Plain");

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    CHECK(engine.GetUiClicks().GetListenerCount() == 1);

    int externalHits = 0;
    const std::uint64_t externalId = UI::AddClickListener(Scene::FindEntityByName("Button"),
                                                          [&]()
                                                          {
                                                              ++externalHits;
                                                          });
    CHECK(externalId != 0);
    CHECK(UI::AddClickListener(Scene::FindEntityByName("Plain"),
                               []()
                               {
                               }) == 0);
    CHECK(engine.GetUiClicks().GetListenerCount() == 2);

    engine.DispatchUiClick(1);
    CHECK(g_ListenerHits == 1);
    CHECK(externalHits == 1);

    Scene::Destroy(Scene::FindEntityByName("First"));
    CHECK(Scene::FindEntityByName("Button")->GetId() == 0);
    engine.DispatchUiClick(0);
    CHECK(g_ListenerHits == 2);
    CHECK(externalHits == 2);

    Scene::Destroy(Scene::FindEntityByName("Owner"));
    CHECK(engine.GetUiClicks().GetListenerCount() == 1);
    engine.DispatchUiClick(0);
    CHECK(g_ListenerHits == 2);
    CHECK(externalHits == 3);

    UI::RemoveClickListener(externalId);
    CHECK(engine.GetUiClicks().GetListenerCount() == 0);

    UI::AddClickListener(Scene::FindEntityByName("Button"),
                         []()
                         {
                         });
    Scene::Destroy(Scene::FindEntityByName("Button"));
    CHECK(engine.GetUiClicks().GetListenerCount() == 0);
    engine.StopPlay(scene);
}

TEST(SdkApi, UiSettersChangeComponents)
{
    CScene scene;
    CEntity& panel = AddNamedEntity(scene, "Panel");
    AddComponent<CUiRectTransformComponent>(panel);
    AddComponent<CImageComponent>(panel);
    AddComponent<CTextComponent>(panel);
    CEntity& scroll = AddNamedEntity(scene, "Scroll");
    AddComponent<CUiRectTransformComponent>(scroll);
    CScrollViewComponent& scrollView = AddComponent<CScrollViewComponent>(scroll);
    scrollView.m_ContentSize = { 4000.0f, 4000.0f };
    CEntity& combo = AddNamedEntity(scene, "Combo");
    AddComponent<CDropdownComponent>(combo).m_vOptions = { { "Low", "" }, { "Medium", "" }, { "High", "" } };

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    CScriptEntity* pPanel = Scene::FindEntityByName("Panel");
    CScriptEntity* pScroll = Scene::FindEntityByName("Scroll");
    CScriptEntity* pCombo = Scene::FindEntityByName("Combo");

    UI::SetSizeDelta(pPanel, Vec2{ 240.0f, 48.0f });
    CHECK(Near(UI::GetSizeDelta(pPanel).x, 240.0f) && Near(UI::GetSizeDelta(pPanel).y, 48.0f));

    UI::SetImage(pPanel, "Knob");
    CHECK(UI::GetImage(pPanel) == "Knob");
    UI::SetImage(pPanel, "");
    CHECK(UI::GetImage(pPanel).empty());
    CHECK(UI::GetImage(pScroll).empty());

    UI::SetFontSize(pPanel, 31.0f);
    CHECK(Near(UI::GetFontSize(pPanel), 31.0f));
    UI::SetFontSize(pPanel, -4.0f);
    CHECK(Near(UI::GetFontSize(pPanel), 1.0f));
    CHECK(UI::GetFontSize(pScroll) == 0.0f);

    CScene* pScene = engine.GetActiveScene();
    const CScrollViewComponent* pScrollView = pScene->m_vEntities[1].GetScrollViewComponent();
    UI::SetScrollPosition(pScroll, Vec2{ 0.25f, 0.0f });
    CHECK(Near(UI::GetScrollPosition(pScroll).x, 0.25f) && Near(UI::GetScrollPosition(pScroll).y, 0.0f));
    CHECK(pScrollView->m_ScrollOffset.x > 0.0f);
    CHECK(pScrollView->m_ScrollOffset.y > pScrollView->m_ScrollOffset.x);
    UI::SetScrollPosition(pScroll, Vec2{ -1.0f, 3.0f });
    CHECK(Near(UI::GetScrollPosition(pScroll).x, 0.0f) && Near(UI::GetScrollPosition(pScroll).y, 1.0f));
    CHECK(Near(pScrollView->m_ScrollOffset.x, 0.0f) && Near(pScrollView->m_ScrollOffset.y, 0.0f));

    UI::SetDropdownValue(pCombo, 2);
    CHECK(UI::GetDropdownValue(pCombo) == 2);
    UI::SetDropdownValue(pCombo, 9);
    CHECK(UI::GetDropdownValue(pCombo) == 2);
    UI::SetDropdownValue(pCombo, -5);
    CHECK(UI::GetDropdownValue(pCombo) == 0);
    CHECK(UI::GetDropdownValue(pPanel) == -1);
    CHECK(UI::GetDropdownOptionCount(pCombo) == 3);
    CHECK(UI::GetDropdownOption(pCombo, 1) == "Medium");
    CHECK(UI::GetDropdownOption(pCombo, 7).empty());
    UI::SetDropdownValue(pCombo, 2);
    UI::SetDropdownOptions(pCombo, { "On", "Off" });
    CHECK(UI::GetDropdownOptionCount(pCombo) == 2 && UI::GetDropdownValue(pCombo) == 1);
    UI::SetDropdownOptions(pCombo, {});
    CHECK(UI::GetDropdownValue(pCombo) == -1);
    engine.StopPlay(scene);
}

TEST(SdkApi, ApplicationSettingsInEditorAreStoredOnly)
{
    CScene scene;
    AddNamedEntity(scene, "Holder");
    auto& engine = quark::script::CScriptEngine::Get();
    engine.SetRuntimeHost(false, "");
    engine.SetDisplaySettings(60, true);
    engine.StartPlay(scene, "");

    CHECK(Application::IsEditor());
    CHECK(Application::GetTargetFrameRate() == 60);
    CHECK(Application::IsVSyncEnabled());
    Application::SetTargetFrameRate(144);
    Application::SetVSync(false);
    CHECK(Application::GetTargetFrameRate() == 144);
    CHECK(!Application::IsVSyncEnabled());
    Application::SetTargetFrameRate(-10);
    CHECK(Application::GetTargetFrameRate() == 0);

    CHECK(!Screen::IsFullscreen());
    Screen::SetFullscreen(true);
    CHECK(Screen::IsFullscreen());

    engine.SetActiveViewportRect(Vec2{ 0.0f, 0.0f }, Vec2{ 1024.0f, 576.0f });
    CHECK(Screen::GetWidth() == 1024 && Screen::GetHeight() == 576);
    engine.StopPlay(scene);
    CHECK(!Screen::IsFullscreen());
    engine.SetActiveViewportRect(Vec2{ 0.0f, 0.0f }, Vec2{ 1280.0f, 720.0f });
}

TEST(SdkApi, CameraConvertsBetweenScreenAndWorld)
{
    CScene scene;
    CEntity& cameraEntity = AddNamedEntity(scene, "Camera");
    cameraEntity.GetTransformComponent()->m_Position = { 0.0f, 0.0f, 10.0f };
    AddComponent<CCameraComponent>(cameraEntity).m_FieldOfView = 90.0f;

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    engine.SetActiveViewportRect(Vec2{ 100.0f, 50.0f }, Vec2{ 800.0f, 400.0f });
    CScriptEntity* pCamera = CameraAPI::GetMainCamera();
    CHECK(pCamera != nullptr);

    CHECK(Near(CameraAPI::WorldToScreenPoint(Vec3{ 0.0f, 0.0f, 0.0f }), Vec3{ 500.0f, 250.0f, 10.0f }));
    CHECK(Near(CameraAPI::WorldToScreenPoint(Vec3{ 0.0f, 10.0f, 0.0f }), Vec3{ 500.0f, 50.0f, 10.0f }));
    const Vec3 worldPoint = { 3.0f, -2.0f, 1.5f };
    CHECK(Near(CameraAPI::ScreenToWorldPoint(CameraAPI::WorldToScreenPoint(worldPoint)), worldPoint));
    const SRay perspectiveRay = CameraAPI::ScreenPointToRay(Vec2{ 500.0f, 250.0f });
    CHECK(Near(perspectiveRay.m_Origin, Vec3{ 0.0f, 0.0f, 10.0f }));
    CHECK(Near(perspectiveRay.m_Direction, Vec3{ 0.0f, 0.0f, -1.0f }));

    CHECK(!CameraAPI::IsOrthographic(pCamera));
    CameraAPI::SetOrthographic(pCamera, true);
    CameraAPI::SetOrthographicSize(pCamera, 5.0f);
    CHECK(CameraAPI::IsOrthographic(pCamera));
    CHECK(Near(CameraAPI::GetOrthographicSize(pCamera), 5.0f));
    CHECK(Near(CameraAPI::WorldToScreenPoint(Vec3{ 0.0f, 5.0f, -30.0f }), Vec3{ 500.0f, 50.0f, 40.0f }));
    CHECK(Near(CameraAPI::WorldToScreenPoint(Vec3{ 10.0f, 0.0f, 0.0f }), Vec3{ 900.0f, 250.0f, 10.0f }));
    CHECK(Near(CameraAPI::ScreenToWorldPoint(CameraAPI::WorldToScreenPoint(worldPoint)), worldPoint));
    const SRay orthoRay = CameraAPI::ScreenPointToRay(Vec2{ 900.0f, 50.0f });
    CHECK(Near(orthoRay.m_Origin, Vec3{ 10.0f, 5.0f, 10.0f }));
    CHECK(Near(orthoRay.m_Direction, Vec3{ 0.0f, 0.0f, -1.0f }));

    CHECK(!CameraAPI::IsSolidColorBackground(pCamera));
    CameraAPI::SetSolidColorBackground(pCamera, true);
    CameraAPI::SetBackgroundColor(pCamera, Color{ 10, 20, 30, 255 });
    CHECK(CameraAPI::IsSolidColorBackground(pCamera));
    const Color background = CameraAPI::GetBackgroundColor(pCamera);
    CHECK(background.r == 10 && background.g == 20 && background.b == 30);

    engine.StopPlay(scene);
    engine.SetActiveViewportRect(Vec2{ 0.0f, 0.0f }, Vec2{ 1280.0f, 720.0f });
}

TEST(SdkApi, CameraConversionsFollowPixelPerfectFrame)
{
    CScene scene;
    CEntity& cameraEntity = AddNamedEntity(scene, "Camera");
    cameraEntity.GetTransformComponent()->m_Position = { 0.0f, 0.0f, 10.0f };
    CCameraComponent& camera = AddComponent<CCameraComponent>(cameraEntity);
    camera.m_Projection = ECameraProjection::ORTHOGRAPHIC;
    camera.m_OrthographicSize = 5.625f;
    AddComponent<CPixelPerfectCameraComponent>(cameraEntity);

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    engine.SetActiveViewportRect(Vec2{ 0.0f, 0.0f }, Vec2{ 1146.0f, 572.0f });
    CHECK(Near(CameraAPI::WorldToScreenPoint(Vec3{ 0.0f, 0.0f, 0.0f }), Vec3{ 573.0f, 286.0f, 10.0f }));
    CHECK(Near(CameraAPI::WorldToScreenPoint(Vec3{ 1.0f, 1.0f, 0.0f }), Vec3{ 621.0f, 238.0f, 10.0f }));
    const Vec3 worldPoint = { 3.0f, -2.0f, 1.5f };
    CHECK(Near(CameraAPI::ScreenToWorldPoint(CameraAPI::WorldToScreenPoint(worldPoint)), worldPoint));

    engine.StopPlay(scene);
    engine.SetActiveViewportRect(Vec2{ 0.0f, 0.0f }, Vec2{ 1280.0f, 720.0f });
}

TEST(SdkApi, CameraComponentSerializesProjectionAndBackground)
{
    CCameraComponent camera;
    camera.m_Projection = ECameraProjection::ORTHOGRAPHIC;
    camera.m_OrthographicSize = 7.5f;
    camera.m_ClearFlags = ECameraClearFlags::SOLID_COLOR;
    camera.m_BackgroundColor = { 1, 2, 3, 255 };
    nlohmann::json json;
    camera.Serialize(json);

    CCameraComponent loaded;
    loaded.Deserialize(json);
    CHECK(loaded.IsOrthographic());
    CHECK(Near(loaded.m_OrthographicSize, 7.5f));
    CHECK(loaded.m_ClearFlags == ECameraClearFlags::SOLID_COLOR);
    CHECK(loaded.m_BackgroundColor.r == 1 && loaded.m_BackgroundColor.g == 2 && loaded.m_BackgroundColor.b == 3);

    Camera3D view = {};
    loaded.ApplyProjection(view);
    CHECK(view.projection == CAMERA_ORTHOGRAPHIC);
    CHECK(Near(view.fovy, 15.0f));

    CCameraComponent legacy;
    legacy.Deserialize(nlohmann::json{ { "field_of_view", 70.0f } });
    CHECK(!legacy.IsOrthographic());
    CHECK(legacy.m_ClearFlags == ECameraClearFlags::SKYBOX);
    CHECK(Near(legacy.m_FieldOfView, 70.0f));
}

TEST(SdkApi, CameraPostProcessIsReadAndClampedFromScripts)
{
    CScene scene;
    CCameraComponent& camera = AddComponent<CCameraComponent>(AddNamedEntity(scene, "Camera"));
    quark::script::CScriptEngine& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    CScriptEntity* pCamera = CameraAPI::GetMainCamera();
    CHECK(pCamera != nullptr);

    SCameraPostProcess settings = CameraAPI::GetPostProcess(pCamera);
    CHECK(!settings.m_Enabled && settings.m_ToneMapping == EToneMapping::PROJECT);
    settings.m_Enabled = true;
    settings.m_ToneMapping = EToneMapping::REINHARD;
    settings.m_Saturation = -250.0f;
    settings.m_VignetteIntensity = 0.5f;
    settings.m_ColorFilter = { 10, 20, 30, 255 };
    CameraAPI::SetPostProcess(pCamera, settings);
    CHECK(camera.m_PostProcess.m_Enabled);
    CHECK(camera.m_PostProcess.m_ToneMapping == quark::EToneMappingMode::REINHARD);
    CHECK(Near(camera.m_PostProcess.m_Saturation, -100.0f));

    const SCameraPostProcess stored = CameraAPI::GetPostProcess(pCamera);
    CHECK(stored.m_Enabled && stored.m_ToneMapping == EToneMapping::REINHARD);
    CHECK(Near(stored.m_VignetteIntensity, 0.5f));
    CHECK(stored.m_ColorFilter.r == 10 && stored.m_ColorFilter.g == 20 && stored.m_ColorFilter.b == 30);
    CHECK(!CameraAPI::GetPostProcess(nullptr).m_Enabled);
    engine.StopPlay(scene);
}

TEST(SdkApi, FogIsReadAndClampedFromScripts)
{
    CScene scene;
    AddNamedEntity(scene, "Entity");
    quark::script::CScriptEngine& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");

    SFog fog = RenderSettings::GetFog();
    CHECK(!fog.m_Enabled && fog.m_Mode == EFogMode::EXPONENTIAL_SQUARED);
    fog.m_Enabled = true;
    fog.m_Mode = EFogMode::LINEAR;
    fog.m_Color = { 1, 2, 3, 255 };
    fog.m_Density = 5.0f;
    fog.m_End = 40.0f;
    RenderSettings::SetFog(fog);
    CHECK(scene.m_Fog.m_Enabled && scene.m_Fog.m_Type == quark::EFogType::LINEAR);
    CHECK(scene.m_Fog.m_Density == quark::fog::MAX_DENSITY);

    const SFog stored = RenderSettings::GetFog();
    CHECK(stored.m_Enabled && stored.m_Mode == EFogMode::LINEAR);
    CHECK(stored.m_Color.r == 1 && stored.m_Color.g == 2 && stored.m_Color.b == 3);
    CHECK(Near(stored.m_End, 40.0f));
    engine.StopPlay(scene);
}

TEST(SdkApi, PlayerPrefsPersistValuesInFile)
{
    const std::filesystem::path directory = MakeTempDirectory("player_prefs");
    const std::string filePath = (directory / "nested" / "playerprefs.json").string();
    {
        quark::script::CPlayerPrefs prefs;
        prefs.Open(filePath);
        CHECK(prefs.IsOpen() && prefs.GetCount() == 0);
        prefs.SetInt("level", 7);
        prefs.SetFloat("volume", 0.25f);
        prefs.SetString("name", "Quark");
        prefs.SetString("temp", "x");
        prefs.DeleteKey("temp");
        CHECK(prefs.IsDirty());
        CHECK(prefs.GetInt("level", 0) == 7);
        CHECK(prefs.GetFloat("level", -1.0f) == -1.0f);
        CHECK(prefs.GetString("missing", "fallback") == "fallback");
        CHECK(prefs.Save());
        CHECK(!prefs.IsDirty());
    }
    CHECK(std::filesystem::is_regular_file(filePath));
    CHECK(!std::filesystem::exists(filePath + ".tmp"));

    quark::script::CPlayerPrefs loaded;
    loaded.Open(filePath);
    CHECK(loaded.GetCount() == 3);
    CHECK(loaded.GetInt("level", 0) == 7);
    CHECK(Near(loaded.GetFloat("volume", 0.0f), 0.25f));
    CHECK(loaded.GetString("name", "") == "Quark");
    CHECK(!loaded.HasKey("temp"));
    loaded.SetInt("level", 8);
    loaded.Open(filePath);
    CHECK(loaded.GetInt("level", 0) == 8);
    loaded.DeleteAll();
    CHECK(loaded.Save());

    quark::script::CPlayerPrefs cleared;
    cleared.Open(filePath);
    CHECK(cleared.GetCount() == 0);

    {
        std::ofstream broken(filePath, std::ios::trunc);
        broken << "{ not json";
    }
    quark::script::CPlayerPrefs recovered;
    recovered.Open(filePath);
    CHECK(recovered.GetCount() == 0);

    std::error_code error;
    std::filesystem::remove_all(directory, error);
}

TEST(SdkApi, ScriptPlayerPrefsUsePersistentDataPath)
{
    auto& engine = quark::script::CScriptEngine::Get();
    const std::filesystem::path directory = MakeTempDirectory("script_player_prefs");
    engine.SetPersistentDataPathOverride(directory.string());

    PlayerPrefs::DeleteAll();
    PlayerPrefs::SetInt("coins", 42);
    PlayerPrefs::SetFloat("speed", 1.5f);
    PlayerPrefs::SetString("hero", "Ada");
    CHECK(PlayerPrefs::GetInt("coins") == 42);
    CHECK(PlayerPrefs::GetInt("absent", 5) == 5);
    CHECK(Near(PlayerPrefs::GetFloat("speed"), 1.5f));
    CHECK(PlayerPrefs::GetString("hero") == "Ada");
    CHECK(PlayerPrefs::GetString("absent", "none") == "none");
    CHECK(PlayerPrefs::HasKey("coins"));
    PlayerPrefs::DeleteKey("coins");
    CHECK(!PlayerPrefs::HasKey("coins"));
    CHECK(PlayerPrefs::Save());
    CHECK(std::filesystem::is_regular_file(directory / "playerprefs.json"));

    quark::script::CPlayerPrefs fromDisk;
    fromDisk.Open((directory / "playerprefs.json").string());
    CHECK(fromDisk.GetString("hero", "") == "Ada");
    CHECK(!fromDisk.HasKey("coins"));

    engine.SetPersistentDataPathOverride("");
    std::error_code error;
    std::filesystem::remove_all(directory, error);
}

TEST(SdkApi, ScenePrefabInstantiateResolvesProjectPaths)
{
    const std::filesystem::path projectDirectory = MakeTempDirectory("prefab_project");
    std::filesystem::create_directories(projectDirectory / "resources" / "Prefabs");

    CScene source;
    const int rootId = AddNamedEntity(source, "Enemy").m_Id;
    source.m_vEntities[0].m_Layer = 9;
    AddNamedEntity(source, "Weapon").m_ParentId = rootId;
    {
        std::ofstream prefabFile(projectDirectory / "resources" / "Prefabs" / "enemy.prefab");
        prefabFile << quark::CSceneDocument::SerializePrefab(source, 0);
    }

    auto& engine = quark::script::CScriptEngine::Get();
    CScene scene;
    AddNamedEntity(scene, "Ground");
    engine.StartPlay(scene, projectDirectory.string());

    CScriptEntity* pEnemy = Scene::Instantiate("Prefabs/enemy.prefab");
    CHECK(pEnemy && pEnemy->GetName() == "Enemy");
    CHECK(pEnemy && pEnemy->GetLayer() == 9);
    CHECK(Scene::Instantiate("resources/Prefabs/enemy") != nullptr);
    CHECK(Scene::Instantiate("Prefabs/missing.prefab") == nullptr);
    CHECK(scene.m_vEntities.size() == 5);
    CScriptEntity* pWeapon = Scene::FindEntityByName("Weapon");
    CHECK(pWeapon && pWeapon->GetParent() != nullptr);

    CPrefabSpawnerScript spawner;
    spawner.SetPropertyAssetRef("EnemyPrefab", SAssetRef("Prefabs/enemy.prefab"));
    spawner.SetPropertyAssetRef("m_Icon", SAssetRef("Textures/icon.png"));
    SAssetRef readBack;
    CHECK(spawner.GetPropertyAssetRef("m_EnemyPrefab", readBack) && readBack.m_Path == "Prefabs/enemy.prefab");
    CHECK(spawner.m_Icon.m_Path == "Textures/icon.png");
    CScriptEntity* pSpawned = Scene::Instantiate(spawner.m_EnemyPrefab);
    CHECK(pSpawned && pSpawned->GetName().rfind("Enemy", 0) == 0);

    const std::filesystem::path headerPath = projectDirectory / "Spawner.h";
    {
        std::ofstream header(headerPath);
        header << "#pragma once\n#include \"QuarkEngine/SDK.h\"\nclass CSpawner : public IScript\n{\npublic:\n"
                  "    SPrefabRef m_EnemyPrefab;\n    SAssetRef m_Icon;\n"
                  "    QUARK_PROPERTIES(QUARK_FIELD(m_EnemyPrefab), QUARK_FIELD(m_Icon))\n};\n";
    }
    quark::script::SParsedScriptInfo headerInfo;
    CHECK(quark::script::CScriptHeaderParser::ParseHeader(headerPath.string(), headerInfo));
    CHECK(headerInfo.m_vFields.size() == 2);
    if (headerInfo.m_vFields.size() == 2)
    {
        CHECK(headerInfo.m_vFields[0].m_Type == quark::script::EScriptFieldType::ASSET_REF);
        CHECK(headerInfo.m_vFields[0].m_AssetFilter == ".prefab");
        CHECK(headerInfo.m_vFields[1].m_AssetFilter.empty());
    }

    engine.StopPlay(scene);
    std::error_code error;
    std::filesystem::remove_all(projectDirectory, error);
}

TEST(SdkApi, CoroutinesWaitResumeAndStop)
{
    g_vCoroutineLog.clear();
    g_CoroutineLocalDestroyed = false;
    CCoroutineScript::s_pInstance = nullptr;
    RegisterScript<CCoroutineScript>("CCoroutineScript");

    CScene scene;
    AddNamedEntity(scene, "Runner", "CCoroutineScript");
    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    CCoroutineScript* pScript = CCoroutineScript::s_pInstance;
    CHECK(pScript != nullptr);
    if (!pScript)
    {
        engine.StopPlay(scene);
        return;
    }

    CHECK(g_vCoroutineLog ==
          std::vector<std::string>({ "count0", "outer-start", "inner-start", "instant", "instant-finished" }));
    CHECK(pScript->m_Counter.IsRunning());
    CHECK(pScript->m_Ticks == 1);

    engine.UpdatePlay(scene, 0.1f);
    CHECK(LogContains("inner-end"));
    CHECK(LogContains("outer-after-inner"));
    CHECK(!LogContains("count1"));
    CHECK(pScript->m_Ticks == 2);

    engine.UpdatePlay(scene, 0.1f);
    CHECK(LogContains("count1"));
    CHECK(!LogContains("opened"));

    pScript->StopCoroutine(pScript->m_Counter);
    CHECK(!pScript->m_Counter.IsRunning());
    pScript->m_Open = true;
    engine.UpdatePlay(scene, 0.1f);
    CHECK(LogContains("opened"));
    for (int i = 0; i < 4; ++i)
    {
        engine.UpdatePlay(scene, 0.1f);
    }
    CHECK(!LogContains("count2"));

    pScript->CancelAllInvokes();
    const int ticksBefore = pScript->m_Ticks;
    engine.UpdatePlay(scene, 0.1f);
    CHECK(pScript->m_Ticks == ticksBefore + 1);

    Time::SetTimeScale(0.0f);
    pScript->StartCoroutine(pScript->Realtime());
    engine.UpdatePlay(scene, 0.1f);
    CHECK(LogContains("realtime"));
    Time::SetTimeScale(1.0f);

    pScript->StopAllCoroutines();
    CHECK(!pScript->m_Ticker.IsRunning());
    const int ticksAfterStop = pScript->m_Ticks;
    engine.UpdatePlay(scene, 0.1f);
    engine.UpdatePlay(scene, 0.1f);
    CHECK(pScript->m_Ticks == ticksAfterStop);
    CHECK(g_CoroutineLocalDestroyed);

    pScript->m_Ticker = pScript->StartCoroutine(pScript->Tick());
    CHECK(pScript->m_Ticker.IsRunning());
    g_CoroutineLocalDestroyed = false;
    engine.StopPlay(scene);
    CHECK(g_CoroutineLocalDestroyed);
    CHECK(!LogContains("invoke"));

    CHECK(!CCoroutineScript().StartCoroutine(CCoroutine()).IsRunning());
}

TEST(SdkApi, PathfindingWalksAroundTilesAndColliders)
{
    CScene scene;
    CEntity& walls = AddNamedEntity(scene, "Walls");
    walls.GetTransformComponent()->m_Position = { 10.0f, 0.0f, 0.0f };
    CTilemapComponent& tilemap = AddComponent<CTilemapComponent>(walls);
    tilemap.m_vTilesets = { "Square" };
    tilemap.m_CellSize = { 2.0f, 2.0f };
    CEntity& crate = AddNamedEntity(scene, "Crate");
    crate.GetTransformComponent()->m_Position = { 15.0f, 1.0f, 0.0f };
    AddComponent<CBoxCollider2DComponent>(crate);

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    engine.UpdatePlay(scene, 0.02f);
    CScriptEntity* pWalls = Scene::FindEntityByName("Walls");
    Vec2i min{ 9, 9 };
    Vec2i size{ 9, 9 };
    CHECK(!Tilemap::GetCellBounds(pWalls, min, size));
    CHECK(min == (Vec2i{ 9, 9 }));
    CHECK(Pathfinding::BuildGrid(pWalls).IsEmpty());
    CHECK(Pathfinding::BuildGrid(nullptr).IsEmpty());
    for (int x = -1; x <= 4; ++x)
    {
        Tilemap::SetTile(pWalls, Vec2i{ x, -1 }, 0);
        Tilemap::SetTile(pWalls, Vec2i{ x, 3 }, 0);
    }
    CHECK(Tilemap::GetCellBounds(pWalls, min, size));
    CHECK(min == (Vec2i{ -1, -1 }));
    CHECK(size == (Vec2i{ 6, 5 }));

    CPathGrid grid = Pathfinding::BuildGrid(pWalls);
    CHECK(!grid.IsWalkable({ 0, -1 }));
    CHECK(grid.IsWalkable({ 0, 0 }));
    const Vec3 from{ 11.0f, 0.5f, 0.0f };
    const Vec3 to{ 18.5f, 1.0f, 0.0f };
    std::vector<Vec3> vPath = Pathfinding::FindPath(grid, pWalls, from, to);
    CHECK(vPath.size() == 1);
    CHECK(Near(vPath.front(), Vec3{ 19.0f, 1.0f, 0.0f }));
    Pathfinding::BlockColliders(grid, pWalls, LayerMask::Everything());
    CHECK(!grid.IsWalkable({ 2, 0 }));
    CHECK(grid.IsWalkable({ 1, 0 }));
    vPath = Pathfinding::FindPath(grid, pWalls, from, to);
    CHECK(vPath.size() > 1);
    CHECK(Near(vPath.back(), Vec3{ 19.0f, 1.0f, 0.0f }));
    CHECK(Pathfinding::FindPath(grid, pWalls, from, from).empty());
    CHECK(Pathfinding::BuildGrid(pWalls, EPathTiles::FLOOR).IsWalkable({ 0, -1 }));
    CHECK(Pathfinding::BuildGrid(pWalls, EPathTiles::OBSTACLES, 1).GetSize() == (Vec2i{ 8, 7 }));
    CPathGrid open({ -1, -1 }, { 6, 5 });
    Pathfinding::BlockTiles(open, pWalls, pWalls);
    CHECK(!open.IsWalkable({ 4, 3 }));
    CHECK(open.IsWalkable({ 4, 2 }));
    engine.StopPlay(scene);
}

TEST(SdkApi, TilemapPaintsAndReadsCells)
{
    CScene scene;
    CEntity& level = AddNamedEntity(scene, "Level");
    level.GetTransformComponent()->m_Position = { 10.0f, 0.0f, 0.0f };
    CTilemapComponent& tilemap = AddComponent<CTilemapComponent>(level);
    tilemap.m_vTilesets = { "Square", "Circle" };
    tilemap.m_CellSize = { 2.0f, 2.0f };
    quark::SRuleTile ground;
    ground.m_Name = "Ground";
    ground.m_Default = { 1, 0 };
    tilemap.m_vRuleTiles.push_back(ground);

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    CScriptEntity* pLevel = Scene::FindEntityByName("Level");
    CHECK(Tilemap::SetTile(pLevel, Vec2i{ 1, -2 }, 0, 0));
    CHECK(!Tilemap::SetTile(pLevel, Vec2i{ 1, -2 }, 0, 0));
    CHECK(!Tilemap::SetTile(pLevel, Vec2i{ 0, 0 }, 0, 7));
    CHECK(Tilemap::HasTile(pLevel, Vec2i{ 1, -2 }));
    CHECK(Tilemap::GetTileset(pLevel, Vec2i{ 1, -2 }) == 0);
    CHECK(Tilemap::GetRuleTile(pLevel, Vec2i{ 1, -2 }) == -1);
    CHECK(Tilemap::FindRuleTile(pLevel, "Ground") == 0);
    CHECK(Tilemap::FindRuleTile(pLevel, "Missing") == -1);
    CHECK(Tilemap::SetRuleTile(pLevel, Vec2i{ 3, 3 }, "Ground"));
    CHECK(!Tilemap::SetRuleTile(pLevel, Vec2i{ 3, 4 }, "Missing"));
    CHECK(Tilemap::GetRuleTile(pLevel, Vec2i{ 3, 3 }) == 0);
    CHECK(Tilemap::GetTileset(pLevel, Vec2i{ 3, 3 }) == 1);
    CHECK(Tilemap::GetTileCount(pLevel) == 2);
    const Vec2i cell = Tilemap::WorldToCell(pLevel, Vec3{ 13.5f, -0.5f, 4.0f });
    CHECK(cell.x == 1 && cell.y == -1);
    CHECK(Near(Tilemap::GetCellCenterWorld(pLevel, Vec2i{ 1, -1 }), Vec3{ 13.0f, -1.0f, 0.0f }));
    CHECK(Tilemap::ClearTile(pLevel, Vec2i{ 1, -2 }));
    CHECK(!Tilemap::ClearTile(pLevel, Vec2i{ 1, -2 }));
    CHECK(Tilemap::GetSprite(pLevel, Vec2i{ 1, -2 }) == -1);
    Tilemap::ClearAllTiles(pLevel);
    CHECK(Tilemap::GetTileCount(pLevel) == 0);
    engine.StopPlay(scene);
}

TEST(SdkApi, TilemapRotatesFlipsAndAnimatesTiles)
{
    CScene scene;
    CEntity& level = AddNamedEntity(scene, "Level");
    CTilemapComponent& tilemap = AddComponent<CTilemapComponent>(level);
    tilemap.m_vTilesets = { "Square" };
    quark::SRuleTile ground;
    ground.m_Default = { 0, 0 };
    tilemap.m_vRuleTiles.push_back(ground);

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    CScriptEntity* pLevel = Scene::FindEntityByName("Level");
    CHECK(Tilemap::SetTile(pLevel, Vec2i{ 0, 0 }, 2, 0, -1, true));
    CHECK(Tilemap::GetSprite(pLevel, Vec2i{ 0, 0 }) == 2);
    CHECK(Tilemap::GetTileRotation(pLevel, Vec2i{ 0, 0 }) == 3);
    CHECK(Tilemap::IsTileFlippedX(pLevel, Vec2i{ 0, 0 }));
    CHECK(!Tilemap::IsTileFlippedY(pLevel, Vec2i{ 0, 0 }));
    CHECK(Tilemap::SetTileTransform(pLevel, Vec2i{ 0, 0 }, 2, false, true));
    CHECK(!Tilemap::SetTileTransform(pLevel, Vec2i{ 0, 0 }, 6, false, true));
    CHECK(Tilemap::GetTileRotation(pLevel, Vec2i{ 0, 0 }) == 2);
    CHECK(Tilemap::IsTileFlippedY(pLevel, Vec2i{ 0, 0 }));
    CHECK(Tilemap::GetSprite(pLevel, Vec2i{ 0, 0 }) == 2);
    CHECK(!Tilemap::SetTileTransform(pLevel, Vec2i{ 5, 5 }, 1));
    CHECK(Tilemap::GetTileRotation(pLevel, Vec2i{ 5, 5 }) == -1);
    CHECK(Tilemap::SetRuleTile(pLevel, Vec2i{ 1, 1 }, 0));
    CHECK(!Tilemap::SetTileTransform(pLevel, Vec2i{ 1, 1 }, 1));
    CHECK(!Tilemap::SetTile(pLevel, Vec2i{ 2, 2 }, 0, 1, 1));

    CHECK(Tilemap::SetAnimatedTile(pLevel, 4, 3, 8.0f));
    CHECK(!Tilemap::SetAnimatedTile(pLevel, 4, 3, 8.0f));
    CHECK(Tilemap::SetAnimatedTile(pLevel, 4, std::vector<int>{ 4, 9, 1 }, 8.0f));
    CHECK(Tilemap::GetAnimatedTileCount(pLevel) == 1);
    CHECK(tilemap.m_vAnimations[0].m_vFrames == std::vector<int>({ 4, 9, 1 }));
    CHECK(Tilemap::SetAnimatedTile(pLevel, 6, 2, 1000.0f));
    CHECK(tilemap.m_vAnimations[1].m_FramesPerSecond == quark::tilemaps::MAX_ANIMATION_FPS);
    CHECK(!Tilemap::SetAnimatedTile(pLevel, 6, 2, 1.0f, 3));
    CHECK(!Tilemap::SetAnimatedTile(pLevel, 6, std::vector<int>{}, 1.0f));
    CHECK(!Tilemap::SetAnimatedTile(pLevel, 6, std::vector<int>{ -1 }, 1.0f));
    CHECK(Tilemap::ClearAnimatedTile(pLevel, 4));
    CHECK(!Tilemap::ClearAnimatedTile(pLevel, 4));
    CHECK(Tilemap::GetAnimatedTileCount(pLevel) == 1);
    engine.StopPlay(scene);
}

TEST(SdkApi, Light2DFollowsScripts)
{
    CScene scene;
    AddComponent<CLight2DComponent>(AddNamedEntity(scene, "Lamp"));
    CEntity& wall = AddNamedEntity(scene, "Wall");
    AddComponent<CShadowCaster2DComponent>(wall);
    AddComponent<CSpriteRendererComponent>(wall);
    AddComponent<CTilemapComponent>(AddNamedEntity(scene, "Level"));
    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    CScriptEntity* pLamp = Scene::FindEntityByName("Lamp");
    CScriptEntity* pWall = Scene::FindEntityByName("Wall");
    CScriptEntity* pLevel = Scene::FindEntityByName("Level");
    CHECK(pLamp && pWall && pLevel);
    CHECK(Light2D::GetKind(pLamp) == ELight2DKind::POINT);
    Light2D::SetKind(pLamp, ELight2DKind::SPOT);
    Light2D::SetIntensity(pLamp, 2.0f);
    Light2D::SetOuterRadius(pLamp, 6.0f);
    Light2D::SetInnerRadius(pLamp, 50.0f);
    Light2D::SetColor(pLamp, Color{ 1, 2, 3, 255 });
    Light2D::SetCastingShadows(pLamp, false);
    Light2D::SetEnabled(pLamp, false);
    CHECK(Light2D::GetKind(pLamp) == ELight2DKind::SPOT);
    CHECK(Light2D::GetIntensity(pLamp) == 2.0f);
    CHECK(Light2D::GetInnerRadius(pLamp) == 6.0f);
    CHECK(Light2D::GetColor(pLamp).b == 3);
    Light2D::SetKind(pLamp, ELight2DKind::DIRECTIONAL);
    Light2D::SetShadowLength(pLamp, 8.0f);
    CHECK(Light2D::GetKind(pLamp) == ELight2DKind::DIRECTIONAL && Light2D::GetShadowLength(pLamp) == 8.0f);
    CHECK(!Light2D::IsCastingShadows(pLamp) && !Light2D::IsEnabled(pLamp));
    CHECK(Light2D::IsLayerAffected(pLamp, "Default"));
    Light2D::SetLayerAffected(pLamp, "Default", false);
    CHECK(!Light2D::IsLayerAffected(pLamp, "Default"));
    Light2D::AffectAllLayers(pLamp);
    CHECK(Light2D::IsLayerAffected(pLamp, "Default") && !Light2D::IsLayerAffected(pLamp, "Missing"));
    CHECK(ShadowCaster2D::IsEnabled(pWall) && !ShadowCaster2D::HasSelfShadows(pWall));
    ShadowCaster2D::SetSelfShadows(pWall, true);
    ShadowCaster2D::SetEnabled(pWall, false);
    CHECK(!ShadowCaster2D::IsEnabled(pWall) && ShadowCaster2D::HasSelfShadows(pWall));
    CHECK(SpriteRenderer::IsReceivingLight(pWall) && Tilemap::IsReceivingLight(pLevel));
    SpriteRenderer::SetReceivingLight(pWall, false);
    Tilemap::SetReceivingLight(pLevel, false);
    CHECK(!SpriteRenderer::IsReceivingLight(pWall) && !Tilemap::IsReceivingLight(pLevel));
    CHECK(Light2D::GetIntensity(pWall) == 0.0f && !ShadowCaster2D::IsEnabled(pLamp));
    Light2D::SetIntensity(nullptr, 1.0f);
    engine.StopPlay(scene);
}

TEST(SdkApi, AnimatorPlaysClipsFromScriptParameters)
{
    CScene scene;
    CCameraComponent& camera = AddComponent<CCameraComponent>(AddNamedEntity(scene, "Camera"));
    CEntity& hero = AddNamedEntity(scene, "Hero");
    CSpriteRendererComponent& renderer = AddComponent<CSpriteRendererComponent>(hero);
    renderer.m_Sprite = "hero.png";
    CAnimatorComponent& animator = AddComponent<CAnimatorComponent>(hero);
    const auto makeClip = [](const std::string& name, const std::vector<int>& vFrames, bool loop)
    {
        quark::SAnimationClip clip;
        clip.m_Name = name;
        clip.m_SampleRate = 10.0f;
        clip.m_LoopTime = loop;
        for (size_t i = 0; i < vFrames.size(); ++i)
        {
            clip.m_vSpriteKeys.push_back({ static_cast<float>(i) * 0.1f, "", vFrames[i] });
        }
        return clip;
    };
    quark::SAnimatorController& controller = animator.m_EmbeddedController;
    animator.m_HasEmbeddedController = true;
    controller.m_vEmbeddedClips = { makeClip("Idle", { 0, 1 }, true), makeClip("Run", { 4, 5, 6 }, true),
                                    makeClip("Attack", { 8, 9 }, false) };
    controller.m_vParameters = { { "Moving", quark::EAnimatorParameterType::BOOL, 0.0f },
                                 { "Attack", quark::EAnimatorParameterType::TRIGGER, 0.0f },
                                 { "Speed", quark::EAnimatorParameterType::FLOAT, 0.5f } };
    quark::SAnimatorLayer& layer = controller.m_vLayers.front();
    const int idle = quark::animator::AddState(layer, "Idle", quark::animator::EmbeddedMotion(0), 0.0f, 0.0f);
    const int run = quark::animator::AddState(layer, "Run", quark::animator::EmbeddedMotion(1), 0.0f, 0.0f);
    const int attack = quark::animator::AddState(layer, "Attack", quark::animator::EmbeddedMotion(2), 0.0f, 0.0f);
    layer.m_vStates[2].m_Tag = "Combat";
    quark::SAnimatorTransition toRun;
    toRun.m_From = idle;
    toRun.m_To = run;
    toRun.m_HasExitTime = false;
    toRun.m_Duration = 0.0f;
    toRun.m_vConditions = { { "Moving", quark::EAnimatorConditionMode::IF } };
    quark::SAnimatorTransition toAttack = toRun;
    toAttack.m_From = quark::animator::ANY_STATE;
    toAttack.m_To = attack;
    toAttack.m_CanTransitionToSelf = false;
    toAttack.m_vConditions = { { "Attack", quark::EAnimatorConditionMode::IF } };
    layer.m_vTransitions = { toRun, toAttack };
    quark::SAnimatorLayer overlay;
    overlay.m_Name = "Overlay";
    overlay.m_Weight = 0.0f;
    controller.m_vLayers.push_back(overlay);

    auto& engine = quark::script::CScriptEngine::Get();
    engine.StartPlay(scene, "");
    CScriptEntity* pHero = Scene::FindEntityByName("Hero");
    CHECK(Animator::GetCurrentClip(pHero).empty());
    CHECK(Near(Animator::GetFloat(pHero, "Speed"), 0.5f));
    engine.UpdatePlay(scene, 0.1f);
    CHECK(Animator::GetCurrentClip(pHero) == "Idle");
    CHECK(renderer.m_SpriteIndex == 1);
    Animator::SetBool(pHero, "Moving", true);
    CHECK(Animator::GetBool(pHero, "Moving"));
    engine.UpdatePlay(scene, 0.01f);
    CHECK(Animator::IsPlaying(pHero, "Run"));
    CHECK(renderer.m_SpriteIndex == 4);
    Animator::SetTrigger(pHero, "Attack");
    engine.UpdatePlay(scene, 0.01f);
    CHECK(Animator::IsPlaying(pHero, "Attack"));
    CHECK(!Animator::GetBool(pHero, "Attack"));
    CHECK(!Animator::IsFinished(pHero));
    engine.UpdatePlay(scene, 0.1f);
    engine.UpdatePlay(scene, 0.1f);
    CHECK(Animator::IsFinished(pHero));
    CHECK(renderer.m_SpriteIndex == 9);
    Animator::SetBool(pHero, "Moving", false);
    CHECK(Animator::Play(pHero, "Idle"));
    CHECK(!Animator::Play(pHero, "Swim"));
    Animator::SetSpeed(pHero, 2.0f);
    CHECK(Near(Animator::GetSpeed(pHero), 2.0f));
    engine.UpdatePlay(scene, 0.1f);
    CHECK(Near(Animator::GetNormalizedTime(pHero), 1.0f));
    Animator::SetInteger(pHero, "Missing", 3);
    CHECK(Animator::GetInteger(pHero, "Missing") == 0);
    Animator::SetSpeed(pHero, 500.0f);
    CHECK(Near(Animator::GetSpeed(pHero), 100.0f));
    Animator::SetSpeed(pHero, 1.0f);
    CHECK(Animator::Play(pHero, "Attack", 0));
    CHECK(Animator::GetCurrentState(pHero) == "Attack");
    CHECK(Animator::GetCurrentStateTag(pHero) == "Combat");
    CHECK(Near(Animator::GetStateLength(pHero), 0.2f));
    CHECK(Animator::CrossFadeInFixedTime(pHero, "Run", 0.2f));
    engine.UpdatePlay(scene, 0.05f);
    CHECK(Animator::IsInTransition(pHero));
    CHECK(Animator::GetNextState(pHero) == "Run");
    CHECK(Near(Animator::GetTransitionProgress(pHero), 0.25f));
    engine.UpdatePlay(scene, 0.1f);
    engine.UpdatePlay(scene, 0.1f);
    CHECK(!Animator::IsInTransition(pHero));
    CHECK(Animator::IsPlaying(pHero, "Run"));
    CHECK(Animator::GetLayerIndex(pHero, "Overlay") == 1);
    CHECK(Animator::GetLayerIndex(pHero, "Missing") == -1);
    Animator::SetLayerWeight(pHero, 1, 0.75f);
    CHECK(Near(Animator::GetLayerWeight(pHero, 1), 0.75f));
    CHECK(Near(Animator::GetLayerWeight(pHero, 0), 1.0f));
    animator.m_CullingMode = EAnimatorCullingMode::CULL_COMPLETELY;
    const float visibleTime = Animator::GetNormalizedTime(pHero);
    renderer.m_Enabled = false;
    engine.UpdatePlay(scene, 0.05f);
    CHECK(Near(Animator::GetNormalizedTime(pHero), visibleTime));
    renderer.m_Enabled = true;
    camera.m_Enabled = false;
    engine.UpdatePlay(scene, 0.05f);
    CHECK(!Near(Animator::GetNormalizedTime(pHero), visibleTime));
    CHECK(!Animator::SetController(pHero, "missing.controller"));
    engine.StopPlay(scene);
    CHECK(Animator::GetCurrentClip(nullptr).empty());
}
