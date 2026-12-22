#include "component.h"
#include "engine/canvas_system.h"
#include "engine/component_factory_registry.h"
#include "engine/scene_document.h"
#include "engine/ui_layout.h"
#include "engine/ui_navigation.h"
#include "scene.h"
#include "test_harness.h"

#include <memory>
#include <string>

namespace
{
    const Vec2 VIEWPORT = { 800.0f, 600.0f };

    int AddElement(CScene& scene, const std::string& name, int parentIndex, const Vec2& position, const Vec2& size)
    {
        CEntity entity;
        entity.m_Name = name;
        entity.m_Id = static_cast<int>(scene.m_vEntities.size()) + 1000;
        entity.m_ParentId = parentIndex >= 0 ? scene.m_vEntities[parentIndex].m_Id : -1;
        scene.m_vEntities.push_back(std::move(entity));
        const int index = static_cast<int>(scene.m_vEntities.size()) - 1;
        scene.m_vEntities[index].GetComponents()->RemoveMeshAndMaterialForUi(false);
        auto pRect = std::make_shared<CUiRectTransformComponent>();
        pRect->m_AnchorMin = { 0.0f, 0.0f };
        pRect->m_AnchorMax = { 0.0f, 0.0f };
        pRect->m_Pivot = { 0.0f, 0.0f };
        pRect->m_AnchoredPosition = position;
        pRect->m_Size = size;
        scene.m_vEntities[index].GetComponents()->AddComponent(pRect);
        return index;
    }

    int AddCanvas(CScene& scene, const std::string& name)
    {
        const int index = AddElement(scene, name, -1, { 0.0f, 0.0f }, VIEWPORT);
        scene.m_vEntities[index].GetComponents()->AddComponent(std::make_shared<CCanvasComponent>());
        return index;
    }

    int AddButton(CScene& scene, const std::string& name, int parentIndex, const Vec2& position)
    {
        const int index = AddElement(scene, name, parentIndex, position, { 100.0f, 40.0f });
        scene.m_vEntities[index].GetComponents()->AddComponent(std::make_shared<CButtonComponent>());
        return index;
    }
} // anonymous

TEST(UiNavigation, HeldDirectionRepeatsAfterADelay)
{
    quark::ui::CUiNavigation navigation;
    CHECK(navigation.Step(2, 1.0) == 2);
    CHECK(navigation.Step(2, 1.2) == -1);
    CHECK(navigation.Step(2, 1.49) == -1);
    CHECK(navigation.Step(2, 1.5) == 2);
    CHECK(navigation.Step(2, 1.55) == -1);
    CHECK(navigation.Step(2, 1.61) == 2);
    CHECK(navigation.Step(0, 1.62) == 0);
    CHECK(navigation.Step(-1, 1.63) == -1);
    CHECK(navigation.Step(0, 1.64) == 0);
}

TEST(UiNavigation, StickHasADeadZone)
{
    CHECK(quark::ui::CUiNavigation::GetStickDirection({ 0.3f, -0.4f }) == -1);
    CHECK(quark::ui::CUiNavigation::GetStickDirection({ 0.1f, -0.9f }) == 0);
    CHECK(quark::ui::CUiNavigation::GetStickDirection({ 0.8f, 0.5f }) == 1);
    CHECK(quark::ui::CUiNavigation::GetStickDirection({ 0.0f, 1.0f }) == 2);
    CHECK(quark::ui::CUiNavigation::GetStickDirection({ -1.0f, 0.2f }) == 3);
}

TEST(UiNavigation, CanvasSelectsItsFirstElementWhenItOpens)
{
    CScene scene;
    const int canvas = AddCanvas(scene, "Menu");
    const int top = AddButton(scene, "Top", canvas, { 0.0f, 300.0f });
    const int bottom = AddButton(scene, "Bottom", canvas, { 0.0f, 100.0f });
    CCanvasComponent* pCanvas = scene.m_vEntities[canvas].GetCanvasComponent();
    pCanvas->m_FirstSelectedId = scene.m_vEntities[bottom].m_Id;
    quark::ui::CCanvasSystem& system = quark::ui::CCanvasSystem::Get();

    system.UpdateSelection(scene);
    CHECK(system.GetSelectedIndex() == bottom);
    system.Navigate(scene, 0, VIEWPORT);
    CHECK(system.GetSelectedIndex() == top);
    system.UpdateSelection(scene);
    CHECK(system.GetSelectedIndex() == top);

    pCanvas->m_Enabled = false;
    system.UpdateSelection(scene);
    CHECK(system.GetSelectedIndex() == -1);
    pCanvas->m_Enabled = true;
    system.UpdateSelection(scene);
    CHECK(system.GetSelectedIndex() == bottom);

    system.SetSelected(scene, -1);
    system.Navigate(scene, 2, VIEWPORT);
    CHECK(system.GetSelectedIndex() == bottom);
    system.SetSelected(scene, -1);
}

TEST(UiNavigation, SelectionFollowsTheEntityWhenIndicesMove)
{
    CScene scene;
    const int extra = AddElement(scene, "Extra", -1, { 0.0f, 0.0f }, { 1.0f, 1.0f });
    const int canvas = AddCanvas(scene, "Menu");
    const int button = AddButton(scene, "Button", canvas, { 0.0f, 0.0f });
    quark::ui::CCanvasSystem& system = quark::ui::CCanvasSystem::Get();
    system.SetSelected(scene, button);
    CHECK(system.GetSelectedIndex() == button);
    const int canvasId = scene.m_vEntities[canvas].m_Id;
    scene.m_vEntities.erase(scene.m_vEntities.begin() + extra);
    CHECK(scene.FindEntityIndexById(canvasId) == canvas - 1);
    system.UpdateSelection(scene);
    CHECK(system.GetSelectedIndex() == button - 1);

    CScene empty;
    system.UpdateSelection(empty);
    CHECK(system.GetSelectedIndex() == -1);
}

TEST(UiNavigation, ScrollViewFollowsTheSelection)
{
    CScene scene;
    const int canvas = AddCanvas(scene, "Menu");
    const int view = AddElement(scene, "View", canvas, { 0.0f, 0.0f }, { 200.0f, 100.0f });
    auto pScroll = std::make_shared<CScrollViewComponent>();
    pScroll->m_ContentSize = { 200.0f, 300.0f };
    pScroll->m_Vertical = true;
    pScroll->m_Horizontal = false;
    scene.m_vEntities[view].GetComponents()->AddComponent(pScroll);
    const int first = AddButton(scene, "First", view, { 0.0f, 60.0f });
    const int last = AddButton(scene, "Last", view, { 0.0f, -100.0f });
    quark::ui::CCanvasSystem& system = quark::ui::CCanvasSystem::Get();
    system.SetSelected(scene, first);
    system.Navigate(scene, 2, VIEWPORT);
    CHECK(system.GetSelectedIndex() == last);
    CHECK_NEAR(pScroll->m_ScrollOffset.y, 100.0f, 0.01f);
    CHECK_NEAR(pScroll->m_NormalizedPosition.y, 0.5f, 0.01f);
    CHECK_NEAR(system.ComputeElementCanvasRect(scene, last, VIEWPORT).y, 0.0f, 0.01f);
    system.Navigate(scene, 0, VIEWPORT);
    CHECK(system.GetSelectedIndex() == first);
    CHECK_NEAR(pScroll->m_ScrollOffset.y, 0.0f, 0.01f);
    system.SetSelected(scene, -1);
}

TEST(UiNavigation, FirstSelectedSurvivesSaving)
{
    CComponentFactoryRegistry registry;
    CScene scene;
    const int canvas = AddCanvas(scene, "Menu");
    const int button = AddButton(scene, "Button", canvas, { 0.0f, 0.0f });
    scene.m_vEntities[canvas].m_Id = canvas;
    scene.m_vEntities[button].m_Id = button;
    scene.m_vEntities[button].m_ParentId = canvas;
    scene.m_vEntities[canvas].GetCanvasComponent()->m_FirstSelectedId = button;
    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(quark::CSceneDocument::Serialize(scene), restored, registry));
    CHECK(restored.m_vEntities[canvas].GetCanvasComponent()->m_FirstSelectedId == restored.m_vEntities[button].m_Id);
    const CCanvasComponent copy = *scene.m_vEntities[canvas].GetCanvasComponent();
    CHECK(copy.m_FirstSelectedId == scene.m_vEntities[button].m_Id);
}

TEST(UiLayout, WrappedTextGrowsInHeight)
{
    CScene scene;
    const int canvas = AddCanvas(scene, "Canvas");
    const int label = AddElement(scene, "Label", canvas, { 0.0f, 0.0f }, { 2000.0f, 10.0f });
    auto pText = std::make_shared<CTextComponent>();
    pText->m_Text = "one two three four five six seven eight nine ten eleven twelve";
    pText->m_FontSize = 20.0f;
    scene.m_vEntities[label].GetComponents()->AddComponent(pText);
    CUiRectTransformComponent* pRect = scene.m_vEntities[label].GetRectTransformComponent();

    const float width = quark::ui::GetLayoutSizes(scene, label, 0, VIEWPORT).m_Preferred;
    const float oneLine = quark::ui::GetLayoutSizes(scene, label, 1, VIEWPORT).m_Preferred;
    CHECK(width > 100.0f && width < 2000.0f);
    pRect->m_Size.x = width;
    CHECK_NEAR(quark::ui::GetLayoutSizes(scene, label, 1, VIEWPORT).m_Preferred, oneLine, 0.01f);
    pRect->m_Size.x = width * 0.6f;
    CHECK_NEAR(quark::ui::GetLayoutSizes(scene, label, 1, VIEWPORT).m_Preferred, oneLine * 2.0f, 0.01f);
    CHECK_NEAR(quark::ui::GetLayoutSizes(scene, label, 0, VIEWPORT).m_Preferred, width, 0.01f);
    pText->m_LineSpacing = 1.5f;
    CHECK_NEAR(quark::ui::GetLayoutSizes(scene, label, 1, VIEWPORT).m_Preferred, oneLine * 2.5f, 0.01f);
    pText->m_HorizontalOverflow = EUiTextOverflow::TRUNCATE;
    CHECK_NEAR(quark::ui::GetLayoutSizes(scene, label, 1, VIEWPORT).m_Preferred, oneLine, 0.01f);
}

TEST(UiLayout, TextWithoutSpacesWrapsBetweenIdeographs)
{
    CTextComponent text;
    text.m_Text = "日本語日本語、日本語日本語。";
    text.m_FontSize = 20.0f;
    quark::ui::CCanvasSystem& system = quark::ui::CCanvasSystem::Get();
    const Vec2 single = system.MeasureTextComponent(text, 0.0f);
    const Vec2 wrapped = system.MeasureTextComponent(text, single.x * 0.6f);
    CHECK(wrapped.x <= single.x * 0.6f + 0.01f);
    CHECK_NEAR(wrapped.y, single.y * 2.0f, 0.01f);
}
