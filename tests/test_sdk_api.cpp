#include "test_harness.h"

#include "QuarkEngine/SDK.h"
#include "component.h"
#include "entity.h"
#include "scene.h"
#include "scripting/script_engine.h"

#include <cmath>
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
    CHECK(engine.GetUiClickListenerCount() == 1);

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
    CHECK(engine.GetUiClickListenerCount() == 2);

    engine.DispatchUiClick(1);
    CHECK(g_ListenerHits == 1);
    CHECK(externalHits == 1);

    Scene::Destroy(Scene::FindEntityByName("First"));
    CHECK(Scene::FindEntityByName("Button")->GetId() == 0);
    engine.DispatchUiClick(0);
    CHECK(g_ListenerHits == 2);
    CHECK(externalHits == 2);

    Scene::Destroy(Scene::FindEntityByName("Owner"));
    CHECK(engine.GetUiClickListenerCount() == 1);
    engine.DispatchUiClick(0);
    CHECK(g_ListenerHits == 2);
    CHECK(externalHits == 3);

    UI::RemoveClickListener(externalId);
    CHECK(engine.GetUiClickListenerCount() == 0);

    UI::AddClickListener(Scene::FindEntityByName("Button"),
                         []()
                         {
                         });
    Scene::Destroy(Scene::FindEntityByName("Button"));
    CHECK(engine.GetUiClickListenerCount() == 0);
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
    CUiComponent& comboUi = AddComponent<CUiComponent>(combo);
    comboUi.m_WidgetType = EGuiWidgetType::COMBO;
    comboUi.m_vItems = { "Low", "Medium", "High" };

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
