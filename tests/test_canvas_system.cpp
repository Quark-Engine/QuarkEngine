#include "test_harness.h"

#include "engine/canvas_system.h"
#include "engine/component_factory_registry.h"
#include "engine/pixel_perfect_renderer.h"
#include "engine/scene_document.h"
#include "engine/transform.h"
#include "scripting/script_component.h"
#include "scripting/script_engine.h"

#include "QuarkCore/QuarkCore.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    std::vector<std::string> s_vDrawnUiText;
    std::vector<float> s_vDrawnUiFontSizes;
    float s_UiTextRotation = 0.0f;
    float s_UiTextCharacterSpacing = 0.0f;

    void CaptureUiText(const char* pText, float x, float y, float fontSize, float lineSpacing, Color color)
    {
        (void)x;
        (void)y;
        (void)lineSpacing;
        (void)color;
        s_vDrawnUiText.emplace_back(pText);
        s_vDrawnUiFontSizes.push_back(fontSize);
    }

    void CaptureTransformedUiText(const char* pText, float x, float y, float fontSize, float rotation, float spacing,
                                  Color color)
    {
        (void)x;
        (void)y;
        (void)color;
        s_vDrawnUiText.emplace_back(pText);
        s_vDrawnUiFontSizes.push_back(fontSize);
        s_UiTextRotation = rotation;
        s_UiTextCharacterSpacing = spacing;
    }

    Vec2 MeasureUiTestText(const char* pText, float fontSize)
    {
        return { static_cast<float>(std::char_traits<char>::length(pText)) * fontSize * 0.5f, fontSize };
    }

    void SetUiTestTextContext(const char* pFontPath, int fontStyle, const char* pMaterialPath)
    {
        (void)pFontPath;
        (void)fontStyle;
        (void)pMaterialPath;
    }

    int AddEntity(CScene& target, const std::string& name, int parentId = -1)
    {
        CEntity added(static_cast<int>(target.m_vEntities.size()));
        added.m_Name = name;
        added.m_ParentId = parentId;
        target.m_vEntities.push_back(added);
        return static_cast<int>(target.m_vEntities.size()) - 1;
    }
} // anonymous

TEST(CanvasComponent, default_properties_and_serialization)
{
    CCanvasComponent canvas;
    CHECK(canvas.m_RenderMode == ECanvasRenderMode::SCREEN_SPACE_OVERLAY);
    CHECK_NEAR(canvas.m_Width, 800.0f, 0.001);
    CHECK_NEAR(canvas.m_Height, 600.0f, 0.001);
    CHECK(canvas.m_SortingOrder == 0);
    CHECK(canvas.m_PixelPerfect == false);

    canvas.m_RenderMode = ECanvasRenderMode::SCREEN_SPACE_CAMERA;
    canvas.m_Width = 1920.0f;
    canvas.m_Height = 1080.0f;
    canvas.m_SortingOrder = 5;
    canvas.m_PixelPerfect = true;
    canvas.m_PlaneDistance = 100.0f;
    canvas.m_EventCameraEntityId = 2;
    canvas.m_OverrideSorting = true;

    nlohmann::json j;
    canvas.Serialize(j);

    CCanvasComponent deserialized;
    deserialized.Deserialize(j);

    CHECK(deserialized.m_RenderMode == ECanvasRenderMode::SCREEN_SPACE_CAMERA);
    CHECK_NEAR(deserialized.m_Width, 1920.0f, 0.001);
    CHECK_NEAR(deserialized.m_Height, 1080.0f, 0.001);
    CHECK(deserialized.m_SortingOrder == 5);
    CHECK(deserialized.m_PixelPerfect == true);
    CHECK_NEAR(deserialized.m_PlaneDistance, 100.0f, 0.001);
    CHECK(deserialized.m_EventCameraEntityId == 2);
    CHECK(deserialized.m_OverrideSorting == true);
}

TEST(CanvasScaler, scale_modes_and_serialization)
{
    CCanvasScalerComponent scaler;
    CHECK(scaler.m_ScaleMode == ECanvasScaleMode::CONSTANT_PIXEL_SIZE);
    scaler.m_ScaleFactor = 2.0f;
    CHECK_NEAR(scaler.ComputeScale({ 1920.0f, 1080.0f }), 2.0f, 0.001);

    scaler.m_ScaleMode = ECanvasScaleMode::SCALE_WITH_SCREEN_SIZE;
    scaler.m_ReferenceResolution = { 400.0f, 300.0f };
    scaler.m_MatchWidthOrHeight = 0.0f;
    CHECK_NEAR(scaler.ComputeScale({ 800.0f, 300.0f }), 2.0f, 0.001);
    scaler.m_MatchWidthOrHeight = 1.0f;
    CHECK_NEAR(scaler.ComputeScale({ 800.0f, 300.0f }), 1.0f, 0.001);
    scaler.m_MatchWidthOrHeight = 0.5f;
    CHECK_NEAR(scaler.ComputeScale({ 800.0f, 300.0f }), std::sqrt(2.0f), 0.001);
    scaler.m_ScreenMatchMode = ECanvasScreenMatchMode::EXPAND;
    CHECK_NEAR(scaler.ComputeScale({ 800.0f, 300.0f }), 1.0f, 0.001);
    scaler.m_ScreenMatchMode = ECanvasScreenMatchMode::SHRINK;
    CHECK_NEAR(scaler.ComputeScale({ 800.0f, 300.0f }), 2.0f, 0.001);

    nlohmann::json json;
    scaler.Serialize(json);
    CCanvasScalerComponent loaded;
    loaded.Deserialize(json);
    CHECK(loaded.m_ScaleMode == ECanvasScaleMode::SCALE_WITH_SCREEN_SIZE);
    CHECK(loaded.m_ScreenMatchMode == ECanvasScreenMatchMode::SHRINK);
    CHECK_NEAR(loaded.m_ReferenceResolution.x, 400.0f, 0.001);
    CHECK_NEAR(loaded.m_MatchWidthOrHeight, 0.5f, 0.001);
}

TEST(RectTransform, stretch_and_center_calculations)
{
    CUiRectTransformComponent centerRect;
    centerRect.m_AnchorMin = { 0.5f, 0.5f };
    centerRect.m_AnchorMax = { 0.5f, 0.5f };
    centerRect.m_Pivot = { 0.5f, 0.5f };
    centerRect.m_AnchoredPosition = { 0.0f, 0.0f };
    centerRect.m_Size = { 200.0f, 100.0f };

    Rectangle rect = centerRect.CalculateLocalRect({ 800.0f, 600.0f });
    CHECK_NEAR(rect.x, 300.0f, 0.001);
    CHECK_NEAR(rect.y, 250.0f, 0.001);
    CHECK_NEAR(rect.width, 200.0f, 0.001);
    CHECK_NEAR(rect.height, 100.0f, 0.001);

    CUiRectTransformComponent stretchRect;
    stretchRect.m_AnchorMin = { 0.0f, 0.0f };
    stretchRect.m_AnchorMax = { 1.0f, 1.0f };
    stretchRect.SetOffsetMin({ 10.0f, 20.0f });
    stretchRect.SetOffsetMax({ -10.0f, -20.0f });

    rect = stretchRect.CalculateLocalRect({ 800.0f, 600.0f });
    CHECK_NEAR(rect.x, 10.0f, 0.001);
    CHECK_NEAR(rect.y, 20.0f, 0.001);
    CHECK_NEAR(rect.width, 780.0f, 0.001);
    CHECK_NEAR(rect.height, 560.0f, 0.001);
    CHECK_NEAR(stretchRect.GetOffsetMin().x, 10.0f, 0.001);
    CHECK_NEAR(stretchRect.GetOffsetMax().y, -20.0f, 0.001);
}

TEST(Mask, serialization)
{
    CMaskComponent mask;
    mask.m_ShowMaskGraphic = false;

    nlohmann::json json;
    mask.Serialize(json);

    CMaskComponent deserialized;
    deserialized.Deserialize(json);
    CHECK(deserialized.m_ShowMaskGraphic == false);
}

TEST(RectMask2D, serialization_and_clone)
{
    CRectMask2DComponent rectMask;
    rectMask.m_aPadding = { 1.0f, 2.0f, 3.0f, 4.0f };
    rectMask.m_aSoftness = { 12, 7 };

    nlohmann::json json;
    rectMask.Serialize(json);

    CRectMask2DComponent deserialized;
    deserialized.Deserialize(json);
    CHECK(deserialized.m_aPadding == rectMask.m_aPadding);
    CHECK(deserialized.m_aSoftness == rectMask.m_aSoftness);

    const std::shared_ptr<IComponent> pClone = CComponentManager::CloneComponent(rectMask);
    CHECK(pClone != nullptr);
    CHECK(pClone->GetType() == COMPONENT_RECT_MASK_2D);
    CHECK(static_cast<const CRectMask2DComponent*>(pClone.get())->m_aSoftness == rectMask.m_aSoftness);
}

TEST(RectTransform, scale_z_serialization)
{
    CUiRectTransformComponent rectTransform;
    rectTransform.m_ScaleZ = 2.5f;

    nlohmann::json json;
    rectTransform.Serialize(json);

    CUiRectTransformComponent deserialized;
    deserialized.Deserialize(json);
    CHECK_NEAR(deserialized.m_ScaleZ, 2.5f, 0.0001);
}

TEST(CanvasSystem, moving_stretched_text_under_button)
{
    CScene scene;

    int canvasIdx = AddEntity(scene, "Canvas");
    auto pCanvas = std::make_shared<CCanvasComponent>();
    scene.m_vEntities[canvasIdx].GetComponents()->AddComponent(pCanvas);

    int buttonIdx = AddEntity(scene, "Button", scene.m_vEntities[canvasIdx].m_Id);
    auto pButton = std::make_shared<CButtonComponent>();
    scene.m_vEntities[buttonIdx].GetComponents()->AddComponent(pButton);
    auto pButtonRect = std::make_shared<CUiRectTransformComponent>();
    pButtonRect->m_AnchoredPosition = { 15.0f, -20.0f };
    pButtonRect->m_Size = { 200.0f, 50.0f };
    scene.m_vEntities[buttonIdx].GetComponents()->AddComponent(pButtonRect);

    int textIdx = AddEntity(scene, "Text", scene.m_vEntities[buttonIdx].m_Id);
    auto pTextRect = std::make_shared<CUiRectTransformComponent>();
    pTextRect->m_AnchorMin = { 0.0f, 0.0f };
    pTextRect->m_AnchorMax = { 1.0f, 1.0f };
    pTextRect->m_Size = { 0.0f, 0.0f };
    scene.m_vEntities[textIdx].GetComponents()->AddComponent(pTextRect);

    quark::ui::CCanvasSystem& system = quark::ui::CCanvasSystem::Get();
    const Vec2 canvasSize = { pCanvas->m_Width, pCanvas->m_Height };
    const Rectangle initialRect = system.ComputeElementCanvasRect(scene, textIdx, canvasSize);

    pTextRect->SetAnchoredPosition({ 44.0f, 25.0f });
    const Rectangle movedRect = system.ComputeElementCanvasRect(scene, textIdx, canvasSize);

    CHECK_NEAR(initialRect.width, 200.0f, 0.001);
    CHECK_NEAR(initialRect.height, 50.0f, 0.001);
    CHECK_NEAR(movedRect.x, initialRect.x + 44.0f, 0.001);
    CHECK_NEAR(movedRect.y, initialRect.y + 25.0f, 0.001);
    CHECK_NEAR(movedRect.width, initialRect.width, 0.001);
    CHECK_NEAR(movedRect.height, initialRect.height, 0.001);

    pTextRect->m_Rotation2D = 90.0f;
    pTextRect->m_Scale2D = { 2.0f, 1.0f };
    const Mat4 textTransform = system.ComputeElementCanvasTransform(scene, textIdx, canvasSize);
    const Vec3 textCenter = textTransform * Vec3{ movedRect.width * 0.5f, movedRect.height * 0.5f, 0.0f };
    const Vec3 textRight = textTransform * Vec3{ movedRect.width, movedRect.height * 0.5f, 0.0f };

    CHECK_NEAR(textCenter.x, movedRect.x + movedRect.width * 0.5f, 0.001);
    CHECK_NEAR(textCenter.y, movedRect.y + movedRect.height * 0.5f, 0.001);
    CHECK_NEAR(textRight.x, textCenter.x, 0.001);
    CHECK_NEAR(textRight.y, textCenter.y + movedRect.width, 0.001);
}

TEST(CanvasSystem, screen_space_scaler_and_raycast)
{
    CScene scene;
    const int canvasIndex = AddEntity(scene, "Canvas");
    auto pCanvas = std::make_shared<CCanvasComponent>();
    pCanvas->m_RenderMode = ECanvasRenderMode::SCREEN_SPACE_OVERLAY;
    scene.m_vEntities[canvasIndex].GetComponents()->AddComponent(pCanvas);
    auto pScaler = std::make_shared<CCanvasScalerComponent>();
    pScaler->m_ScaleMode = ECanvasScaleMode::SCALE_WITH_SCREEN_SIZE;
    pScaler->m_ReferenceResolution = { 400.0f, 300.0f };
    scene.m_vEntities[canvasIndex].GetComponents()->AddComponent(pScaler);
    scene.m_vEntities[canvasIndex].GetComponents()->AddComponent(std::make_shared<CGraphicRaycasterComponent>());

    const int buttonIndex = AddEntity(scene, "Button", scene.m_vEntities[canvasIndex].m_Id);
    auto pButton = std::make_shared<CButtonComponent>();
    scene.m_vEntities[buttonIndex].GetComponents()->AddComponent(pButton);
    scene.m_vEntities[buttonIndex].GetComponents()->AddComponent(std::make_shared<CImageComponent>());
    auto pRectTransform = std::make_shared<CUiRectTransformComponent>();
    pRectTransform->m_AnchorMin = { 0.5f, 0.5f };
    pRectTransform->m_AnchorMax = { 0.5f, 0.5f };
    pRectTransform->m_Pivot = { 0.5f, 0.5f };
    pRectTransform->m_AnchoredPosition = { 0.0f, 0.0f };
    pRectTransform->m_Size = { 100.0f, 40.0f };
    scene.m_vEntities[buttonIndex].GetComponents()->AddComponent(pRectTransform);

    const int maskIndex = AddEntity(scene, "Mask", scene.m_vEntities[canvasIndex].m_Id);
    auto pMaskRect = std::make_shared<CUiRectTransformComponent>();
    pMaskRect->m_AnchorMin = { 0.5f, 0.5f };
    pMaskRect->m_AnchorMax = { 0.5f, 0.5f };
    pMaskRect->m_Pivot = { 0.5f, 0.5f };
    pMaskRect->m_AnchoredPosition = { 0.0f, 0.0f };
    pMaskRect->m_Size = { 100.0f, 100.0f };
    scene.m_vEntities[maskIndex].GetComponents()->AddComponent(pMaskRect);
    auto pMaskImage = std::make_shared<CImageComponent>();
    pMaskImage->m_RaycastTarget = false;
    scene.m_vEntities[maskIndex].GetComponents()->AddComponent(pMaskImage);
    scene.m_vEntities[maskIndex].GetComponents()->AddComponent(std::make_shared<CMaskComponent>());

    const int clippedButtonIndex = AddEntity(scene, "Clipped Button", scene.m_vEntities[maskIndex].m_Id);
    scene.m_vEntities[clippedButtonIndex].GetComponents()->AddComponent(std::make_shared<CButtonComponent>());
    scene.m_vEntities[clippedButtonIndex].GetComponents()->AddComponent(std::make_shared<CImageComponent>());
    auto pClippedRect = std::make_shared<CUiRectTransformComponent>();
    pClippedRect->m_AnchorMin = { 0.5f, 0.5f };
    pClippedRect->m_AnchorMax = { 0.5f, 0.5f };
    pClippedRect->m_Pivot = { 0.5f, 0.5f };
    pClippedRect->m_AnchoredPosition = { 60.0f, 0.0f };
    pClippedRect->m_Size = { 60.0f, 40.0f };
    scene.m_vEntities[clippedButtonIndex].GetComponents()->AddComponent(pClippedRect);

    quark::ui::CCanvasSystem& system = quark::ui::CCanvasSystem::Get();
    pScaler->m_MatchWidthOrHeight = 0.0f;
    CHECK_NEAR(system.ComputeScreenSpaceCanvasScale(scene, canvasIndex, { 800.0f, 300.0f }), 2.0f, 0.001);
    pScaler->m_MatchWidthOrHeight = 1.0f;
    CHECK_NEAR(system.ComputeScreenSpaceCanvasScale(scene, canvasIndex, { 800.0f, 300.0f }), 1.0f, 0.001);
    pScaler->m_MatchWidthOrHeight = 0.5f;
    CHECK_NEAR(system.ComputeScreenSpaceCanvasScale(scene, canvasIndex, { 800.0f, 300.0f }), std::sqrt(2.0f), 0.001);
    pScaler->m_Enabled = false;
    CHECK_NEAR(system.ComputeScreenSpaceCanvasScale(scene, canvasIndex, { 800.0f, 300.0f }), 1.0f, 0.001);
    pScaler->m_Enabled = true;

    const quark::ui::SUiViewport viewport({ 20.0f, 30.0f }, { 800.0f, 600.0f });
    const Rectangle buttonRect = system.ComputeElementCanvasRect(scene, buttonIndex, { 400.0f, 300.0f });
    const Mat4 buttonTransform = system.ComputeElementCanvasTransform(scene, buttonIndex, { 400.0f, 300.0f });
    const Vec3 buttonCenter = buttonTransform * Vec3{ 50.0f, 20.0f, 0.0f };
    CHECK_NEAR(buttonRect.x, 150.0f, 0.001);
    CHECK_NEAR(buttonRect.y, 130.0f, 0.001);
    CHECK_NEAR(buttonCenter.x, 200.0f, 0.001);
    CHECK_NEAR(buttonCenter.y, 150.0f, 0.001);

    const quark::ui::SCanvasHitResult hit = system.PickScreenSpaceUiElement(scene, viewport, { 420.0f, 330.0f });
    CHECK(hit.m_Hit == true);
    CHECK(hit.m_CanvasEntityIndex == canvasIndex);
    CHECK(hit.m_HitEntityIndex == buttonIndex);

    const quark::ui::SCanvasHitResult clippedHit = system.PickScreenSpaceUiElement(scene, viewport, { 500.0f, 330.0f });
    CHECK(clippedHit.m_Hit == true);
    CHECK(clippedHit.m_HitEntityIndex == clippedButtonIndex);

    const quark::ui::SCanvasHitResult clippedMiss =
        system.PickScreenSpaceUiElement(scene, viewport, { 524.0f, 330.0f });
    CHECK(clippedMiss.m_Hit == false);

    const quark::ui::SCanvasHitResult miss = system.PickScreenSpaceUiElement(scene, viewport, { 120.0f, 130.0f });
    CHECK(miss.m_Hit == false);

    pCanvas->m_RenderMode = ECanvasRenderMode::SCREEN_SPACE_CAMERA;
    const quark::ui::SCanvasHitResult cameraCanvasHit =
        system.PickScreenSpaceUiElement(scene, viewport, { 420.0f, 330.0f });
    CHECK(cameraCanvasHit.m_Hit == true);
    CHECK(cameraCanvasHit.m_HitEntityIndex == buttonIndex);

    scene.m_vEntities[canvasIndex].Get<CGraphicRaycasterComponent>()->m_Enabled = false;
    CHECK(system.PickScreenSpaceUiElement(scene, viewport, { 420.0f, 330.0f }).m_Hit == false);
}

TEST(Selectable, color_block_tween_and_serialization)
{
    SUiColorTween tween;
    tween.m_To = { 0, 0, 0, 255 };
    tween.Start({ 200, 100, 50, 255 }, 1.0f, 10.0);
    const Color start = tween.Evaluate(10.0);
    CHECK(start.r == 0 && start.g == 0);
    const Color half = tween.Evaluate(10.5);
    CHECK(half.r >= 99 && half.r <= 101);
    const Color done = tween.Evaluate(12.0);
    CHECK(done.r == 200 && done.g == 100 && done.b == 50);

    CButtonComponent button;
    button.m_Selectable.m_Interactable = false;
    button.m_Selectable.m_Transition = EUiTransition::SPRITE_SWAP;
    button.m_Selectable.m_TargetGraphicId = 4;
    button.m_Selectable.m_Colors.m_PressedColor = { 10, 20, 30, 40 };
    button.m_Selectable.m_Colors.m_ColorMultiplier = 2.0f;
    button.m_Selectable.m_Colors.m_FadeDuration = 0.25f;
    button.m_Selectable.m_SpriteState.m_PressedSprite = "Knob";
    button.m_Selectable.m_Navigation.m_Mode = EUiNavigation::EXPLICIT;
    button.m_Selectable.m_Navigation.m_aSelectOnIds = { 10, 11, 12, 13 };
    button.m_vOnClick = { { -1, "OnPlay" }, { 7, "OnAudio" } };

    nlohmann::json json;
    button.Serialize(json);
    CButtonComponent loaded;
    loaded.Deserialize(json);
    const SUiSelectable& selectable = loaded.m_Selectable;
    CHECK(!selectable.m_Interactable);
    CHECK(selectable.m_Transition == EUiTransition::SPRITE_SWAP);
    CHECK(selectable.m_TargetGraphicId == 4);
    CHECK(selectable.m_Colors.m_PressedColor.r == 10 && selectable.m_Colors.m_PressedColor.a == 40);
    CHECK_NEAR(selectable.m_Colors.m_ColorMultiplier, 2.0f, 0.001);
    CHECK_NEAR(selectable.m_Colors.m_FadeDuration, 0.25f, 0.001);
    CHECK(selectable.m_SpriteState.m_PressedSprite == "Knob");
    CHECK(selectable.m_Navigation.m_Mode == EUiNavigation::EXPLICIT);
    CHECK(selectable.m_Navigation.m_aSelectOnIds == button.m_Selectable.m_Navigation.m_aSelectOnIds);
    CHECK(loaded.m_vOnClick.size() == 2);
    CHECK(loaded.m_vOnClick[0].m_TargetEntityId == -1 && loaded.m_vOnClick[0].m_Action == "OnPlay");
    CHECK(loaded.m_vOnClick[1].m_TargetEntityId == 7 && loaded.m_vOnClick[1].m_Action == "OnAudio");

    std::vector<int> vVisited;
    loaded.ForEachEntityReference(
        [&vVisited](int& entityId)
        {
            vVisited.push_back(entityId);
        });
    CHECK(std::find(vVisited.begin(), vVisited.end(), 4) != vVisited.end());
    CHECK(std::find(vVisited.begin(), vVisited.end(), 7) != vVisited.end());
    CHECK(std::find(vVisited.begin(), vVisited.end(), 12) != vVisited.end());

    bool clicked = false;
    button.m_fnOnClick = [&clicked]()
    {
        clicked = true;
    };
    button.m_fnOnClick();
    CHECK(clicked == true);
}

TEST(EventTrigger, entries_serialize)
{
    CEventTriggerComponent trigger;
    trigger.m_vEntries.push_back({ EUiEventType::POINTER_ENTER, { { -1, "OnHover" } } });
    trigger.m_vEntries.push_back({ EUiEventType::DROP, { { 3, "OnDrop" }, { -1, "OnDropSelf" } } });

    nlohmann::json json;
    trigger.Serialize(json);

    CEventTriggerComponent deserialized;
    deserialized.Deserialize(json);
    CHECK(deserialized.m_vEntries.size() == 2);
    CHECK(deserialized.m_vEntries[0].m_Event == EUiEventType::POINTER_ENTER);
    CHECK(deserialized.m_vEntries[0].m_vCalls.size() == 1);
    CHECK(deserialized.m_vEntries[0].m_vCalls[0].m_Action == "OnHover");
    CHECK(deserialized.m_vEntries[1].m_Event == EUiEventType::DROP);
    CHECK(deserialized.m_vEntries[1].m_vCalls.size() == 2);
    CHECK(deserialized.m_vEntries[1].m_vCalls[0].m_TargetEntityId == 3);
}

TEST(SliderAndToggle, values_and_serialization)
{
    CSliderComponent slider;
    slider.m_MinValue = 0.0f;
    slider.m_MaxValue = 10.0f;
    slider.m_WholeNumbers = true;
    slider.SetNormalizedValue(0.36f);
    CHECK_NEAR(slider.m_Value, 4.0f, 0.001);
    CHECK_NEAR(slider.GetNormalizedValue(), 0.4f, 0.001);
    CHECK_NEAR(slider.ClampValue(42.0f), 10.0f, 0.001);
    slider.m_FillRectId = 5;
    slider.m_HandleRectId = 6;
    slider.m_Direction = EUiSliderDirection::TOP_TO_BOTTOM;
    slider.m_vOnValueChanged = { { 2, "OnVolume" } };

    nlohmann::json sliderJson;
    slider.Serialize(sliderJson);
    CSliderComponent loadedSlider;
    loadedSlider.Deserialize(sliderJson);
    CHECK(loadedSlider.m_FillRectId == 5);
    CHECK(loadedSlider.m_HandleRectId == 6);
    CHECK(loadedSlider.m_Direction == EUiSliderDirection::TOP_TO_BOTTOM);
    CHECK(loadedSlider.m_WholeNumbers);
    CHECK_NEAR(loadedSlider.m_Value, 4.0f, 0.001);
    CHECK(loadedSlider.m_vOnValueChanged.size() == 1);

    CToggleComponent toggle;
    toggle.m_IsOn = false;
    toggle.m_ToggleTransition = EUiToggleTransition::NONE;
    toggle.m_GraphicId = 8;
    toggle.m_GroupId = 9;
    nlohmann::json toggleJson;
    toggle.Serialize(toggleJson);
    CToggleComponent loadedToggle;
    loadedToggle.Deserialize(toggleJson);
    CHECK(!loadedToggle.m_IsOn);
    CHECK(loadedToggle.m_ToggleTransition == EUiToggleTransition::NONE);
    CHECK(loadedToggle.m_GraphicId == 8);
    CHECK(loadedToggle.m_GroupId == 9);
}

TEST(CanvasText, layout_wrapping_and_transformed_spacing)
{
    quark::gui::CGuiSystem& gui = quark::gui::CGuiSystem::Get();
    const SGuiBackend previousBackend = gui.GetBackend();
    SGuiBackend backend;
    backend.pfnDrawText = &CaptureUiText;
    backend.pfnDrawTextTransformed = &CaptureTransformedUiText;
    backend.pfnMeasureText = &MeasureUiTestText;
    backend.pfnSetTextContext = &SetUiTestTextContext;
    gui.SetBackend(backend);

    SGuiWidgetDesc widget;
    widget.m_WidgetId = 1;
    widget.m_WidgetType = EGuiWidgetType::TEXT;
    widget.m_Position = { 10.0f, 20.0f };
    widget.m_Size = { 50.0f, 60.0f };
    widget.m_Text = "alpha beta gamma";
    widget.m_TextFontSize = 10.0f;
    widget.m_TextRotation = 30.0f;
    widget.m_TextCharacterSpacing = 1.0f;
    std::vector<SGuiWidgetDesc*> vWidgets = { &widget };
    s_vDrawnUiText.clear();
    s_vDrawnUiFontSizes.clear();

    gui.RenderOnly(vWidgets);
    CHECK(s_vDrawnUiText.size() > 1);
    CHECK_NEAR(s_UiTextRotation, 30.0f, 0.001);
    CHECK_NEAR(s_UiTextCharacterSpacing, 1.0f, 0.001);

    widget.m_TextHorizontalOverflow = 1;
    widget.m_TextRotation = 0.0f;
    widget.m_TextCharacterSpacing = 0.0f;
    s_vDrawnUiText.clear();
    gui.RenderOnly(vWidgets);
    gui.SetBackend(previousBackend);

    CHECK(s_vDrawnUiText.size() == 1);
    CHECK(s_vDrawnUiText[0] == "alpha beta gamma");
}

TEST(ImageAndPanel, serialization_round_trip)
{
    CImageComponent image;
    image.m_SourceTexture = "assets/textures/ui_frame.png";
    image.m_Color = { 255, 128, 64, 255 };
    image.m_Material = "assets/materials/ui.mat";
    image.m_RaycastTarget = false;
    image.m_ImageType = EUiImageType::SLICED;
    image.m_PreserveAspect = true;
    image.m_FillCenter = false;
    image.m_aBorder = { 12.0f, 8.0f, 14.0f, 10.0f };
    image.m_FillMethod = EUiFillMethod::RADIAL_90;
    image.m_FillOrigin = 2;
    image.m_FillClockwise = false;
    image.m_FillAmount = 0.3f;
    image.m_PixelsPerUnitMultiplier = 2.0f;
    image.m_aRaycastPadding = { 1.0f, 2.0f, 3.0f, 4.0f };
    image.m_Maskable = false;

    nlohmann::json jImg;
    image.Serialize(jImg);
    CImageComponent dImg;
    dImg.Deserialize(jImg);
    CHECK(dImg.m_SourceTexture == "assets/textures/ui_frame.png");
    CHECK(dImg.m_Color.r == 255 && dImg.m_Color.g == 128 && dImg.m_Color.b == 64);
    CHECK(dImg.m_Material == "assets/materials/ui.mat");
    CHECK(dImg.m_RaycastTarget == false);
    CHECK(dImg.m_ImageType == EUiImageType::SLICED);
    CHECK(dImg.m_PreserveAspect == true);
    CHECK(dImg.m_FillCenter == false);
    CHECK_NEAR(dImg.m_aBorder[0], 12.0f, 0.001);
    CHECK_NEAR(dImg.m_aBorder[3], 10.0f, 0.001);
    CHECK(dImg.m_FillMethod == EUiFillMethod::RADIAL_90);
    CHECK(dImg.m_FillOrigin == 2);
    CHECK(!dImg.m_FillClockwise);
    CHECK_NEAR(dImg.m_FillAmount, 0.3f, 0.001);
    CHECK_NEAR(dImg.m_PixelsPerUnitMultiplier, 2.0f, 0.001);
    CHECK_NEAR(dImg.m_aRaycastPadding[3], 4.0f, 0.001);
    CHECK(!dImg.m_Maskable);

    CPanelComponent panel;
    panel.m_BackgroundImage = "assets/textures/panel_bg.png";
    panel.m_BackgroundColor = { 30, 30, 40, 200 };
    panel.m_RaycastTarget = true;

    nlohmann::json jPnl;
    panel.Serialize(jPnl);
    CPanelComponent dPnl;
    dPnl.Deserialize(jPnl);
    CHECK(dPnl.m_BackgroundImage == "assets/textures/panel_bg.png");
    CHECK(dPnl.m_BackgroundColor.r == 30 && dPnl.m_BackgroundColor.a == 200);
    CHECK(dPnl.m_RaycastTarget == true);
}

TEST(CanvasSystem, coordinate_conversions_and_world_raycast)
{
    quark::ui::CCanvasSystem& system = quark::ui::CCanvasSystem::Get();

    CCanvasComponent canvas;
    canvas.m_RenderMode = ECanvasRenderMode::WORLD_SPACE;
    canvas.m_Width = 800.0f;
    canvas.m_Height = 600.0f;

    Mat4 canvasWorld = Mat4::scale(0.01f, 0.01f, 0.01f);

    Vec3 worldPos = system.CanvasToWorld(canvas, canvasWorld, { 400.0f, 300.0f });
    CHECK_NEAR(worldPos.x, 0.0f, 0.001);
    CHECK_NEAR(worldPos.y, 0.0f, 0.001);
    CHECK_NEAR(worldPos.z, 0.0f, 0.001);

    Vec2 canvasPos = system.WorldToCanvas(canvas, canvasWorld, worldPos);
    CHECK_NEAR(canvasPos.x, 400.0f, 0.001);
    CHECK_NEAR(canvasPos.y, 300.0f, 0.001);

    Vec3 cornerWorld = system.CanvasToWorld(canvas, canvasWorld, { 0.0f, 0.0f });
    CHECK_NEAR(cornerWorld.x, -4.0f, 0.001);
    CHECK_NEAR(cornerWorld.y, -3.0f, 0.001);
    CHECK_NEAR(cornerWorld.z, 0.0f, 0.001);

    CScene scene;
    Ray ray;
    ray.position = { 0.0f, 0.0f, 5.0f };
    ray.direction = { 0.0f, 0.0f, -1.0f };

    Vec2 hitPoint = { 0.0f, 0.0f };
    float hitDist = 0.0f;
    bool hit = system.RaycastWorldCanvas(scene, canvas, canvasWorld, ray, hitPoint, hitDist);
    CHECK(hit == true);
    CHECK_NEAR(hitDist, 5.0f, 0.001);
    CHECK_NEAR(hitPoint.x, 400.0f, 0.001);
    CHECK_NEAR(hitPoint.y, 300.0f, 0.001);

    ray.direction = { 0.0f, 0.0f, 1.0f };
    hit = system.RaycastWorldCanvas(scene, canvas, canvasWorld, ray, hitPoint, hitDist);
    CHECK(hit == false);
}

TEST(CanvasSystem, scene_document_full_ui_round_trip)
{
    CComponentFactoryRegistry registry;
    CScene scene;

    int canvasIdx = AddEntity(scene, "UICanvas", -1);
    auto pCanvas = std::make_shared<CCanvasComponent>();
    pCanvas->m_RenderMode = ECanvasRenderMode::WORLD_SPACE;
    pCanvas->m_Width = 800.0f;
    pCanvas->m_Height = 600.0f;
    scene.m_vEntities[canvasIdx].GetComponents()->AddComponent(pCanvas);
    auto* pCanvasTrans = scene.m_vEntities[canvasIdx].GetTransformComponent();
    pCanvasTrans->m_Position = { 0.0f, 1.5f, 0.0f };
    pCanvasTrans->m_Scale = { 0.005f, 0.005f, 0.005f };

    int panelIdx = AddEntity(scene, "BackgroundPanel", scene.m_vEntities[canvasIdx].m_Id);
    auto pPanel = std::make_shared<CPanelComponent>();
    pPanel->m_BackgroundColor = { 20, 24, 30, 220 };
    scene.m_vEntities[panelIdx].GetComponents()->AddComponent(pPanel);
    auto pPanelRect = std::make_shared<CUiRectTransformComponent>();
    pPanelRect->m_AnchorMin = { 0.0f, 0.0f };
    pPanelRect->m_AnchorMax = { 1.0f, 1.0f };
    scene.m_vEntities[panelIdx].GetComponents()->AddComponent(pPanelRect);

    int btnIdx = AddEntity(scene, "StartButton", scene.m_vEntities[panelIdx].m_Id);
    auto pButton = std::make_shared<CButtonComponent>();
    pButton->m_Selectable.m_Colors.m_NormalColor = { 50, 150, 250, 255 };
    pButton->m_Selectable.m_TargetGraphicId = 3;
    pButton->m_vOnClick = { { 3, "OnPlay" } };
    scene.m_vEntities[btnIdx].GetComponents()->AddComponent(pButton);
    auto pBtnRect = std::make_shared<CUiRectTransformComponent>();
    pBtnRect->m_AnchoredPosition = { 0.0f, -50.0f };
    pBtnRect->m_Size = { 200.0f, 50.0f };
    scene.m_vEntities[btnIdx].GetComponents()->AddComponent(pBtnRect);

    int textIdx = AddEntity(scene, "BtnText", scene.m_vEntities[btnIdx].m_Id);
    auto pText = std::make_shared<CTextComponent>();
    pText->m_Text = "Play Game";
    pText->m_FontSize = 20.0f;
    pText->m_Color = WHITE;
    scene.m_vEntities[textIdx].GetComponents()->AddComponent(pText);

    const std::string doc = quark::CSceneDocument::Serialize(scene);
    CHECK(!doc.empty());

    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(doc, restored, registry));
    CHECK(restored.m_vEntities.size() == 4);

    CEntity& rCanvasEnt = restored.m_vEntities[0];
    CHECK(rCanvasEnt.GetCanvasComponent() != nullptr);
    CHECK(rCanvasEnt.GetCanvasComponent()->m_RenderMode == ECanvasRenderMode::WORLD_SPACE);
    CHECK_NEAR(rCanvasEnt.GetCanvasComponent()->m_Width, 800.0f, 0.001);

    CEntity& rPanelEnt = restored.m_vEntities[1];
    CHECK(rPanelEnt.GetPanelComponent() != nullptr);
    CHECK(rPanelEnt.GetPanelComponent()->m_BackgroundColor.r == 20);

    CEntity& rBtnEnt = restored.m_vEntities[2];
    CHECK(rBtnEnt.GetButtonComponent() != nullptr);
    CHECK(rBtnEnt.GetButtonComponent()->m_Selectable.m_Colors.m_NormalColor.r == 50);
    CHECK(rBtnEnt.GetButtonComponent()->m_Selectable.m_TargetGraphicId == 3);
    CHECK(rBtnEnt.GetButtonComponent()->m_vOnClick.size() == 1);

    CEntity& rTextEnt = restored.m_vEntities[3];
    CHECK(rTextEnt.GetTextComponent() != nullptr);
    CHECK(rTextEnt.GetTextComponent()->m_Text == "Play Game");
}

TEST(CanvasSystem, example_scene_creation)
{
    CComponentFactoryRegistry registry;
    CScene scene;

    int camIdx = AddEntity(scene, "Main Camera", -1);
    auto* pCamTrans = scene.m_vEntities[camIdx].GetTransformComponent();
    pCamTrans->m_Position = { 0.0f, 1.5f, 5.0f };
    pCamTrans->m_Rotation = { 0.0f, 0.0f, 0.0f };
    auto pCamera = std::make_shared<CCameraComponent>();
    pCamera->m_FieldOfView = 60.0f;
    scene.m_vEntities[camIdx].GetComponents()->AddComponent(pCamera);

    int lightIdx = AddEntity(scene, "Directional Light", -1);
    auto* pLightTrans = scene.m_vEntities[lightIdx].GetTransformComponent();
    pLightTrans->m_Position = { 5.0f, 10.0f, -5.0f };
    pLightTrans->m_Rotation = { 45.0f, -30.0f, 0.0f };
    auto pLight = std::make_shared<CLightComponent>();
    pLight->m_Light.m_Light.type = LIGHT_DIRECTIONAL;
    pLight->m_Light.m_Color = WHITE;
    pLight->m_Light.m_Intensity = 1.0f;
    scene.m_vEntities[lightIdx].GetComponents()->AddComponent(pLight);

    int canvasIdx = AddEntity(scene, "UI Canvas", -1);
    scene.m_vEntities[canvasIdx].GetComponents()->RemoveMeshAndMaterialForUi(true);
    auto* pCanvasTrans = scene.m_vEntities[canvasIdx].GetTransformComponent();
    pCanvasTrans->m_Position = { 0.0f, 1.5f, 0.0f };
    pCanvasTrans->m_Rotation = { 0.0f, 0.0f, 0.0f };
    pCanvasTrans->m_Scale = { 0.005f, 0.005f, 0.005f };
    const Mat4 cameraWorld = quark::ComposeWorld(scene, camIdx);
    const Vec3 cameraPosition = cameraWorld * Vec3{ 0.0f, 0.0f, 0.0f };
    const Vec3 cameraForward = cameraWorld * Vec3{ 0.0f, 0.0f, -1.0f } - cameraPosition;
    const Vec3 canvasPosition = quark::ComposeWorld(scene, canvasIdx) * Vec3{ 0.0f, 0.0f, 0.0f };
    CHECK(cameraForward.dot(canvasPosition - cameraPosition) > 0.0f);
    auto pCanvas = std::make_shared<CCanvasComponent>();
    pCanvas->m_RenderMode = ECanvasRenderMode::WORLD_SPACE;
    pCanvas->m_Width = 800.0f;
    pCanvas->m_Height = 600.0f;
    scene.m_vEntities[canvasIdx].GetComponents()->AddComponent(pCanvas);

    int panelIdx = AddEntity(scene, "Background Panel", scene.m_vEntities[canvasIdx].m_Id);
    scene.m_vEntities[panelIdx].GetComponents()->RemoveMeshAndMaterialForUi(false);
    auto pPanel = std::make_shared<CPanelComponent>();
    pPanel->m_BackgroundColor = { 25, 30, 45, 230 };
    scene.m_vEntities[panelIdx].GetComponents()->AddComponent(pPanel);
    auto pPanelRect = std::make_shared<CUiRectTransformComponent>();
    pPanelRect->m_AnchorMin = { 0.0f, 0.0f };
    pPanelRect->m_AnchorMax = { 1.0f, 1.0f };
    pPanelRect->m_Pivot = { 0.5f, 0.5f };
    pPanelRect->m_Size = { 0.0f, 0.0f };
    scene.m_vEntities[panelIdx].GetComponents()->AddComponent(pPanelRect);

    int titleIdx = AddEntity(scene, "Title Text", scene.m_vEntities[panelIdx].m_Id);
    scene.m_vEntities[titleIdx].GetComponents()->RemoveMeshAndMaterialForUi(false);
    auto pTitleText = std::make_shared<CTextComponent>();
    pTitleText->m_Text = "QUARK ENGINE CANVAS";
    pTitleText->m_FontSize = 40.0f;
    pTitleText->m_Color = { 255, 215, 0, 255 };
    pTitleText->m_HorizontalAlignment = EUiTextAlignment::CENTER;
    pTitleText->m_VerticalAlignment = EUiTextVerticalAlignment::MIDDLE;
    scene.m_vEntities[titleIdx].GetComponents()->AddComponent(pTitleText);
    auto pTitleRect = std::make_shared<CUiRectTransformComponent>();
    pTitleRect->m_AnchorMin = { 0.5f, 0.8f };
    pTitleRect->m_AnchorMax = { 0.5f, 0.8f };
    pTitleRect->m_Pivot = { 0.5f, 0.5f };
    pTitleRect->m_AnchoredPosition = { 0.0f, 0.0f };
    pTitleRect->m_Size = { 600.0f, 60.0f };
    scene.m_vEntities[titleIdx].GetComponents()->AddComponent(pTitleRect);

    auto createButton = [&](const std::string& name, const std::string& label, float posY, Color normColor)
    {
        int btnId = AddEntity(scene, name, scene.m_vEntities[panelIdx].m_Id);
        scene.m_vEntities[btnId].GetComponents()->RemoveMeshAndMaterialForUi(false);
        auto pBtn = std::make_shared<CButtonComponent>();
        pBtn->m_Selectable.m_Colors.m_NormalColor = normColor;
        pBtn->m_Selectable.m_Colors.m_HighlightedColor = { static_cast<unsigned char>(std::min(255, normColor.r + 35)),
                                                           static_cast<unsigned char>(std::min(255, normColor.g + 35)),
                                                           static_cast<unsigned char>(std::min(255, normColor.b + 35)),
                                                           255 };
        pBtn->m_Selectable.m_Colors.m_PressedColor = { static_cast<unsigned char>(normColor.r / 2),
                                                       static_cast<unsigned char>(normColor.g / 2),
                                                       static_cast<unsigned char>(normColor.b / 2), 255 };
        scene.m_vEntities[btnId].GetComponents()->AddComponent(pBtn);
        auto pBtnRect = std::make_shared<CUiRectTransformComponent>();
        pBtnRect->m_AnchorMin = { 0.5f, 0.5f };
        pBtnRect->m_AnchorMax = { 0.5f, 0.5f };
        pBtnRect->m_Pivot = { 0.5f, 0.5f };
        pBtnRect->m_AnchoredPosition = { 0.0f, posY };
        pBtnRect->m_Size = { 300.0f, 50.0f };
        scene.m_vEntities[btnId].GetComponents()->AddComponent(pBtnRect);

        int textId = AddEntity(scene, name + " Text", scene.m_vEntities[btnId].m_Id);
        scene.m_vEntities[textId].GetComponents()->RemoveMeshAndMaterialForUi(false);
        auto pBtnText = std::make_shared<CTextComponent>();
        pBtnText->m_Text = label;
        pBtnText->m_FontSize = 24.0f;
        pBtnText->m_Color = WHITE;
        pBtnText->m_HorizontalAlignment = EUiTextAlignment::CENTER;
        pBtnText->m_VerticalAlignment = EUiTextVerticalAlignment::MIDDLE;
        scene.m_vEntities[textId].GetComponents()->AddComponent(pBtnText);
        auto pTextRect = std::make_shared<CUiRectTransformComponent>();
        pTextRect->m_AnchorMin = { 0.0f, 0.0f };
        pTextRect->m_AnchorMax = { 1.0f, 1.0f };
        pTextRect->m_Pivot = { 0.5f, 0.5f };
        pTextRect->m_Size = { 0.0f, 0.0f };
        scene.m_vEntities[textId].GetComponents()->AddComponent(pTextRect);
    };

    createButton("Start Button", "Start Game", 40.0f, Color{ 40, 140, 240, 255 });
    createButton("Settings Button", "Settings", -30.0f, Color{ 60, 160, 120, 255 });
    createButton("Exit Button", "Exit", -100.0f, Color{ 200, 60, 60, 255 });

    const std::string serialized = quark::CSceneDocument::Serialize(scene);
    CHECK(!serialized.empty());

    std::filesystem::create_directories("assets/scenes");
    std::ofstream outScene("assets/scenes/canvas_world_space.json");
    CHECK(outScene.is_open());
    outScene << serialized;
    outScene.close();

    std::filesystem::create_directories("projects/canvas_world_space");
    std::ofstream outProjScene("projects/canvas_world_space/scene.json");
    CHECK(outProjScene.is_open());
    outProjScene << serialized;
    outProjScene.close();

    nlohmann::json projManifest;
    projManifest["name"] = "Canvas World Space Example";
    projManifest["version"] = "1.0.0";
    projManifest["scene"] = "scene.json";
    std::ofstream outProj("projects/canvas_world_space/canvas_world_space.quarkproj");
    CHECK(outProj.is_open());
    outProj << projManifest.dump(4);
    outProj.close();

    std::ifstream inScene("assets/scenes/canvas_world_space.json");
    CHECK(inScene.is_open());
    std::stringstream buffer;
    buffer << inScene.rdbuf();

    CScene loadedScene;
    CHECK(quark::CSceneDocument::Deserialize(buffer.str(), loadedScene, registry));
    CHECK(loadedScene.m_vEntities.size() == 11);
}

TEST(CanvasSystem, new_ui_widgets_and_layout_groups)
{
    CComponentFactoryRegistry registry;
    CScene scene;

    const int canvasIdx = AddEntity(scene, "Canvas", -1);
    scene.m_vEntities[canvasIdx].GetComponents()->RemoveMeshAndMaterialForUi(true);
    auto pCanvas = std::make_shared<CCanvasComponent>();
    pCanvas->m_Width = 800.0f;
    pCanvas->m_Height = 600.0f;
    scene.m_vEntities[canvasIdx].GetComponents()->AddComponent(pCanvas);

    const int hGroupIdx = AddEntity(scene, "HGroup", scene.m_vEntities[canvasIdx].m_Id);
    scene.m_vEntities[hGroupIdx].GetComponents()->RemoveMeshAndMaterialForUi(false);
    auto pHRect = std::make_shared<CUiRectTransformComponent>();
    pHRect->m_AnchorMin = { 0.0f, 0.0f };
    pHRect->m_AnchorMax = { 0.0f, 0.0f };
    pHRect->m_Pivot = { 0.0f, 0.0f };
    pHRect->m_AnchoredPosition = { 0.0f, 0.0f };
    pHRect->m_Size = { 400.0f, 100.0f };
    scene.m_vEntities[hGroupIdx].GetComponents()->AddComponent(pHRect);

    auto pHLayout = std::make_shared<CHorizontalLayoutComponent>();
    pHLayout->m_Padding = { 10.0f, 10.0f, 5.0f, 5.0f };
    pHLayout->m_Spacing = 20.0f;
    pHLayout->m_ChildControlWidth = true;
    pHLayout->m_ChildForceExpandWidth = true;
    pHLayout->m_ChildControlHeight = true;
    pHLayout->m_ChildForceExpandHeight = true;
    scene.m_vEntities[hGroupIdx].GetComponents()->AddComponent(pHLayout);

    const int sliderIdx = AddEntity(scene, "Slider", scene.m_vEntities[hGroupIdx].m_Id);
    scene.m_vEntities[sliderIdx].GetComponents()->RemoveMeshAndMaterialForUi(false);
    scene.m_vEntities[sliderIdx].GetComponents()->AddComponent(std::make_shared<CUiRectTransformComponent>());
    auto pSlider = std::make_shared<CSliderComponent>();
    pSlider->m_MinValue = 0.0f;
    pSlider->m_MaxValue = 10.0f;
    pSlider->m_WholeNumbers = true;
    pSlider->SetNormalizedValue(0.36f);
    CHECK_NEAR(pSlider->m_Value, 4.0f, 0.001f);
    scene.m_vEntities[sliderIdx].GetComponents()->AddComponent(pSlider);

    const int toggleIdx = AddEntity(scene, "Toggle", scene.m_vEntities[hGroupIdx].m_Id);
    scene.m_vEntities[toggleIdx].GetComponents()->RemoveMeshAndMaterialForUi(false);
    scene.m_vEntities[toggleIdx].GetComponents()->AddComponent(std::make_shared<CUiRectTransformComponent>());
    auto pToggle = std::make_shared<CToggleComponent>();
    pToggle->m_IsOn = true;
    scene.m_vEntities[toggleIdx].GetComponents()->AddComponent(pToggle);

    quark::ui::CCanvasSystem::Get().ApplyCanvasLayoutGroups(scene, canvasIdx, { 800.0f, 600.0f });

    const Rectangle sliderRect =
        quark::ui::CCanvasSystem::Get().ComputeElementCanvasRect(scene, sliderIdx, { 800.0f, 600.0f });
    const Rectangle toggleRect =
        quark::ui::CCanvasSystem::Get().ComputeElementCanvasRect(scene, toggleIdx, { 800.0f, 600.0f });
    CHECK_NEAR(sliderRect.x, 10.0f, 0.01f);
    CHECK_NEAR(sliderRect.width, 180.0f, 0.01f);
    CHECK_NEAR(sliderRect.height, 90.0f, 0.01f);
    CHECK_NEAR(toggleRect.x, 210.0f, 0.01f);
    CHECK_NEAR(toggleRect.width, 180.0f, 0.01f);

    const int gridIdx = AddEntity(scene, "Grid", scene.m_vEntities[canvasIdx].m_Id);
    scene.m_vEntities[gridIdx].GetComponents()->RemoveMeshAndMaterialForUi(false);
    auto pGridRect = std::make_shared<CUiRectTransformComponent>();
    pGridRect->m_AnchorMin = { 0.0f, 0.0f };
    pGridRect->m_AnchorMax = { 0.0f, 0.0f };
    pGridRect->m_Pivot = { 0.0f, 0.0f };
    pGridRect->m_AnchoredPosition = { 0.0f, 200.0f };
    pGridRect->m_Size = { 300.0f, 200.0f };
    scene.m_vEntities[gridIdx].GetComponents()->AddComponent(pGridRect);
    auto pGrid = std::make_shared<CGridLayoutComponent>();
    pGrid->m_CellSize = { 80.0f, 40.0f };
    pGrid->m_Spacing = { 10.0f, 10.0f };
    pGrid->m_Constraint = EUiGridConstraint::FIXED_COLUMN_COUNT;
    pGrid->m_ConstraintCount = 2;
    scene.m_vEntities[gridIdx].GetComponents()->AddComponent(pGrid);

    for (int c = 0; c < 3; ++c)
    {
        const int cellIdx = AddEntity(scene, "Cell" + std::to_string(c), scene.m_vEntities[gridIdx].m_Id);
        scene.m_vEntities[cellIdx].GetComponents()->RemoveMeshAndMaterialForUi(false);
        scene.m_vEntities[cellIdx].GetComponents()->AddComponent(std::make_shared<CUiRectTransformComponent>());
        scene.m_vEntities[cellIdx].GetComponents()->AddComponent(std::make_shared<CProgressBarComponent>());
    }

    quark::ui::CCanvasSystem::Get().ApplyCanvasLayoutGroups(scene, canvasIdx, { 800.0f, 600.0f });
    const Rectangle cell0Rect =
        quark::ui::CCanvasSystem::Get().ComputeElementCanvasRect(scene, gridIdx + 1, { 800.0f, 600.0f });
    const Rectangle cell1Rect =
        quark::ui::CCanvasSystem::Get().ComputeElementCanvasRect(scene, gridIdx + 2, { 800.0f, 600.0f });
    const Rectangle cell2Rect =
        quark::ui::CCanvasSystem::Get().ComputeElementCanvasRect(scene, gridIdx + 3, { 800.0f, 600.0f });
    CHECK_NEAR(cell1Rect.x - cell0Rect.x, 90.0f, 0.01f);
    CHECK_NEAR(cell0Rect.y - cell2Rect.y, 50.0f, 0.01f);

    const std::string doc = quark::CSceneDocument::Serialize(scene);
    CScene restored;
    CHECK(quark::CSceneDocument::Deserialize(doc, restored, registry));
    CHECK(restored.m_vEntities[sliderIdx].GetSliderComponent() != nullptr);
    CHECK(restored.m_vEntities[toggleIdx].GetToggleComponent() != nullptr);
    CHECK(restored.m_vEntities[hGroupIdx].GetHorizontalLayoutComponent() != nullptr);
    CHECK(restored.m_vEntities[gridIdx].GetGridLayoutComponent() != nullptr);
}

TEST(CanvasSystem, scripting_sdk_scene_management_and_new_field_types)
{
    auto& scriptEngine = quark::script::CScriptEngine::Get();
    scriptEngine.ClearLogs();

    quark::script::Debug::Log("Hello Info");
    quark::script::Debug::LogWarning("Hello Warn");
    quark::script::Debug::LogError("Hello Error");
    const auto vLogs = scriptEngine.GetLogs();
    CHECK(vLogs.size() == 3);
    CHECK(vLogs[0].m_Message == "Hello Info");
    CHECK(vLogs[1].m_Level == quark::script::EScriptLogLevel::WARNING);
    CHECK(vLogs[2].m_Level == quark::script::EScriptLogLevel::ERR);

    CScriptComponent scriptComp;
    scriptComp.m_ScriptName = "PlayerController";
    quark::script::SScriptField colorField;
    colorField.m_Name = "m_TintColor";
    colorField.m_Type = quark::script::EScriptFieldType::COLOR;
    colorField.m_ColorValue = { 12, 34, 56, 200 };
    scriptComp.m_vFields.push_back(colorField);

    quark::script::SScriptField entityRefField;
    entityRefField.m_Name = "m_TargetEntity";
    entityRefField.m_Type = quark::script::EScriptFieldType::ENTITY_REF;
    entityRefField.m_EntityIdValue = 42;
    scriptComp.m_vFields.push_back(entityRefField);

    quark::script::SScriptField assetRefField;
    assetRefField.m_Name = "m_WeaponPrefab";
    assetRefField.m_Type = quark::script::EScriptFieldType::ASSET_REF;
    assetRefField.m_AssetPathValue = "resources/sword.prefab";
    scriptComp.m_vFields.push_back(assetRefField);

    nlohmann::json scriptJson;
    scriptComp.Serialize(scriptJson);

    CScriptComponent restoredScript;
    restoredScript.Deserialize(scriptJson);
    CHECK(restoredScript.m_vFields.size() == 3);
    CHECK(restoredScript.m_vFields[0].m_Type == quark::script::EScriptFieldType::COLOR);
    CHECK(restoredScript.m_vFields[0].m_ColorValue.r == 12);
    CHECK(restoredScript.m_vFields[0].m_ColorValue.g == 34);
    CHECK(restoredScript.m_vFields[1].m_Type == quark::script::EScriptFieldType::ENTITY_REF);
    CHECK(restoredScript.m_vFields[1].m_EntityIdValue == 42);
    CHECK(restoredScript.m_vFields[2].m_Type == quark::script::EScriptFieldType::ASSET_REF);
    CHECK(restoredScript.m_vFields[2].m_AssetPathValue == "resources/sword.prefab");

    CScene scene;
    const int playerIdx = AddEntity(scene, "Player", -1);
    scene.m_vEntities[playerIdx].m_vTags.push_back("Hero");
    const int enemy1Idx = AddEntity(scene, "Goblin", -1);
    scene.m_vEntities[enemy1Idx].m_vTags.push_back("Enemy");
    const int enemy2Idx = AddEntity(scene, "Orc", -1);
    scene.m_vEntities[enemy2Idx].m_vTags.push_back("Enemy");

    scriptEngine.StartPlay(scene, "");
    quark::script::CScriptEntity* pPlayer = quark::script::Scene::FindEntityByName("Player");
    CHECK(pPlayer != nullptr);
    CHECK(pPlayer->GetName() == "Player");

    const auto vEnemies = quark::script::Scene::FindEntitiesWithTag("Enemy");
    CHECK(vEnemies.size() == 2);

    quark::script::CScriptEntity* pCloned = quark::script::Scene::Instantiate(pPlayer);
    CHECK(pCloned != nullptr);
    CHECK(scene.m_vEntities.size() == 4);

    quark::script::Scene::Destroy(pCloned);
    CHECK(scene.m_vEntities.size() == 3);
    scriptEngine.StopPlay(scene);
}

TEST(CanvasSystem, CopiedUiComponentsDoNotShareRuntimeResources)
{
    CImageComponent image;
    image.m_SourceTexture = "ui/heart.png";
    image.m_FillAmount = 0.25f;
    image.m_RuntimeTexture.id = 41;
    image.m_TextureLoaded = true;
    image.m_LoadedTexturePath = "ui/heart.png";

    CImageComponent imageCopy(image);
    CHECK(imageCopy.m_SourceTexture == "ui/heart.png");
    CHECK(imageCopy.m_FillAmount == 0.25f);
    CHECK(imageCopy.m_RuntimeTexture.id == 0);
    CHECK(!imageCopy.m_TextureLoaded);
    CHECK(imageCopy.m_LoadedTexturePath.empty());

    CImageComponent imageAssigned;
    imageAssigned = image;
    CHECK(imageAssigned.m_SourceTexture == "ui/heart.png");
    CHECK(imageAssigned.m_RuntimeTexture.id == 0);
    CHECK(!imageAssigned.m_TextureLoaded);

    CPanelComponent panel;
    panel.m_BackgroundImage = "ui/panel.png";
    panel.m_RuntimeTexture.id = 42;
    panel.m_TextureLoaded = true;
    CPanelComponent panelCopy(panel);
    CHECK(panelCopy.m_BackgroundImage == "ui/panel.png");
    CHECK(panelCopy.m_RuntimeTexture.id == 0);
    CHECK(!panelCopy.m_TextureLoaded);

    CCanvasComponent canvas;
    canvas.m_Width = 640.0f;
    canvas.m_RuntimeTexture.id = 43;
    canvas.m_QuadModelInitialized = true;
    canvas.m_CanvasDirty = false;
    CCanvasComponent canvasCopy(canvas);
    CHECK(canvasCopy.m_Width == 640.0f);
    CHECK(canvasCopy.m_RuntimeTexture.id == 0);
    CHECK(!canvasCopy.m_QuadModelInitialized);
    CHECK(canvasCopy.m_CanvasDirty);

    image.m_RuntimeTexture = {};
    image.m_TextureLoaded = false;
    panel.m_RuntimeTexture = {};
    panel.m_TextureLoaded = false;
    canvas.m_RuntimeTexture = {};
    canvas.m_QuadModelInitialized = false;
}

TEST(CanvasGroup, serialization_and_clone)
{
    CCanvasGroupComponent group;
    CHECK_NEAR(group.m_Alpha, 1.0f, 0.001);
    CHECK(group.m_Interactable);
    CHECK(group.m_BlocksRaycasts);
    CHECK(!group.m_IgnoreParentGroups);

    group.m_Alpha = 0.25f;
    group.m_Interactable = false;
    group.m_BlocksRaycasts = false;
    group.m_IgnoreParentGroups = true;
    nlohmann::json json;
    group.Serialize(json);

    CCanvasGroupComponent loaded;
    loaded.Deserialize(json);
    CHECK_NEAR(loaded.m_Alpha, 0.25f, 0.001);
    CHECK(!loaded.m_Interactable);
    CHECK(!loaded.m_BlocksRaycasts);
    CHECK(loaded.m_IgnoreParentGroups);

    json["alpha"] = 4.0f;
    loaded.Deserialize(json);
    CHECK_NEAR(loaded.m_Alpha, 1.0f, 0.001);

    CScene scene;
    const int index = AddEntity(scene, "Group");
    scene.m_vEntities[index].GetComponents()->AddComponent(std::make_shared<CCanvasGroupComponent>(group));
    CEntity copy = scene.m_vEntities[index];
    CHECK(copy.GetCanvasGroupComponent() != nullptr);
    CHECK(copy.GetCanvasGroupComponent() != scene.m_vEntities[index].GetCanvasGroupComponent());
    CHECK_NEAR(copy.GetCanvasGroupComponent()->m_Alpha, 0.25f, 0.001);
}

TEST(CanvasGroup, nested_groups_combine_and_control_raycasts)
{
    CScene scene;
    const int canvasIndex = AddEntity(scene, "Canvas");
    auto pCanvas = std::make_shared<CCanvasComponent>();
    pCanvas->m_RenderMode = ECanvasRenderMode::SCREEN_SPACE_OVERLAY;
    scene.m_vEntities[canvasIndex].GetComponents()->AddComponent(pCanvas);
    scene.m_vEntities[canvasIndex].GetComponents()->AddComponent(std::make_shared<CGraphicRaycasterComponent>());

    auto addButton = [&scene](const std::string& name, int parentId)
    {
        const int index = AddEntity(scene, name, parentId);
        scene.m_vEntities[index].GetComponents()->AddComponent(std::make_shared<CButtonComponent>());
        scene.m_vEntities[index].GetComponents()->AddComponent(std::make_shared<CImageComponent>());
        auto pRect = std::make_shared<CUiRectTransformComponent>();
        pRect->m_AnchorMin = { 0.5f, 0.5f };
        pRect->m_AnchorMax = { 0.5f, 0.5f };
        pRect->m_Pivot = { 0.5f, 0.5f };
        pRect->m_AnchoredPosition = { 0.0f, 0.0f };
        pRect->m_Size = { 100.0f, 40.0f };
        scene.m_vEntities[index].GetComponents()->AddComponent(pRect);
        return index;
    };

    const int backIndex = addButton("Back", scene.m_vEntities[canvasIndex].m_Id);
    const int screenIndex = AddEntity(scene, "Screen", scene.m_vEntities[canvasIndex].m_Id);
    auto pScreenRect = std::make_shared<CUiRectTransformComponent>();
    pScreenRect->m_AnchorMin = { 0.0f, 0.0f };
    pScreenRect->m_AnchorMax = { 1.0f, 1.0f };
    pScreenRect->m_AnchoredPosition = { 0.0f, 0.0f };
    pScreenRect->m_Size = { 0.0f, 0.0f };
    scene.m_vEntities[screenIndex].GetComponents()->AddComponent(pScreenRect);
    auto pScreenGroup = std::make_shared<CCanvasGroupComponent>();
    pScreenGroup->m_Alpha = 0.5f;
    scene.m_vEntities[screenIndex].GetComponents()->AddComponent(pScreenGroup);
    const int frontIndex = addButton("Front", scene.m_vEntities[screenIndex].m_Id);
    auto pFrontGroup = std::make_shared<CCanvasGroupComponent>();
    pFrontGroup->m_Alpha = 0.5f;
    scene.m_vEntities[frontIndex].GetComponents()->AddComponent(pFrontGroup);

    quark::ui::CCanvasSystem& system = quark::ui::CCanvasSystem::Get();
    CHECK_NEAR(system.ResolveCanvasGroup(scene, backIndex).m_Alpha, 1.0f, 0.001);
    CHECK_NEAR(system.ResolveCanvasGroup(scene, frontIndex).m_Alpha, 0.25f, 0.001);

    pFrontGroup->m_IgnoreParentGroups = true;
    CHECK_NEAR(system.ResolveCanvasGroup(scene, frontIndex).m_Alpha, 0.5f, 0.001);
    pFrontGroup->m_IgnoreParentGroups = false;

    pScreenGroup->m_Interactable = false;
    CHECK(!system.ResolveCanvasGroup(scene, frontIndex).m_Interactable);
    CHECK(system.ResolveCanvasGroup(scene, backIndex).m_Interactable);
    pScreenGroup->m_Interactable = true;

    const quark::ui::SUiViewport viewport({ 0.0f, 0.0f }, { 400.0f, 300.0f });
    CHECK(system.PickScreenSpaceUiElement(scene, viewport, { 200.0f, 150.0f }).m_HitEntityIndex == frontIndex);

    pScreenGroup->m_BlocksRaycasts = false;
    CHECK(system.PickScreenSpaceUiElement(scene, viewport, { 200.0f, 150.0f }).m_HitEntityIndex == backIndex);

    pScreenGroup->m_Enabled = false;
    CHECK(system.PickScreenSpaceUiElement(scene, viewport, { 200.0f, 150.0f }).m_HitEntityIndex == frontIndex);
    CHECK_NEAR(system.ResolveCanvasGroup(scene, frontIndex).m_Alpha, 0.5f, 0.001);
}

TEST(ScriptComponent, EntityReferenceFieldsAreVisitedForRemapping)
{
    CScriptComponent script;
    quark::script::SScriptField target;
    target.m_Name = "m_Target";
    target.m_Type = quark::script::EScriptFieldType::ENTITY_REF;
    target.m_EntityIdValue = 5;
    quark::script::SScriptField speed;
    speed.m_Name = "m_Speed";
    speed.m_Type = quark::script::EScriptFieldType::INT;
    speed.m_IntValue = 5;
    script.m_vFields = { target, speed };

    CHECK(CComponentManager::CanReferenceEntities(COMPONENT_SCRIPT));
    script.ForEachEntityReference(
        [](int& entityId)
        {
            entityId = entityId == 5 ? 2 : -1;
        });
    CHECK(script.m_vFields[0].m_EntityIdValue == 2);
    CHECK(script.m_vFields[1].m_IntValue == 5);
}

TEST(PixelPerfectUi, maps_window_points_to_target_pixels)
{
    CPixelPerfectCameraComponent camera;
    camera.m_ReferenceResolutionX = 320;
    camera.m_ReferenceResolutionY = 180;
    camera.m_CropFrame = EPixelPerfectCropFrame::WINDOWBOX;
    const SPixelPerfectFrame frame = camera.ComputeFrame(1000, 700);
    CHECK(frame.m_Zoom == 3.0f);
    CHECK(frame.m_Destination.x == 20.0f);
    CHECK(frame.m_Destination.y == 80.0f);

    const quark::ui::SUiViewport window({ 0.0f, 0.0f }, { 1000.0f, 700.0f });
    const quark::ui::SUiViewport target = quark::CPixelPerfectRenderer::MakeUiViewport(frame, window);
    const Vec2 mapped = target.ToViewportSpace({ 20.0f + 100.0f * 3.0f, 80.0f + 50.0f * 3.0f });
    CHECK(std::fabs(mapped.x - target.m_WindowPos.x - 100.0f) < 0.001f);
    CHECK(std::fabs(mapped.y - target.m_WindowPos.y - 50.0f) < 0.001f);
    CHECK(target.m_WindowSize.x == 320.0f);
    CHECK(target.m_WindowSize.y == 180.0f);
}

TEST(PixelPerfectUi, follows_scaled_editor_viewport)
{
    CPixelPerfectCameraComponent camera;
    camera.m_ReferenceResolutionX = 320;
    camera.m_ReferenceResolutionY = 180;
    camera.m_CropFrame = EPixelPerfectCropFrame::WINDOWBOX;
    const SPixelPerfectFrame frame = camera.ComputeFrame(2000, 1400);
    CHECK(frame.m_Zoom == 6.0f);

    quark::ui::SUiViewport gameView({ 100.0f, 50.0f }, { 2000.0f, 1400.0f });
    gameView.m_PointerScale = { 2.0f, 2.0f };
    const quark::ui::SUiViewport target = quark::CPixelPerfectRenderer::MakeUiViewport(frame, gameView);
    const Vec2 texturePoint = { frame.m_Destination.x + 100.0f * frame.m_Zoom,
                                frame.m_Destination.y + 50.0f * frame.m_Zoom };
    const Vec2 screenPoint = { 100.0f + texturePoint.x / 2.0f, 50.0f + texturePoint.y / 2.0f };
    const Vec2 mapped = target.ToViewportSpace(screenPoint);
    CHECK(std::fabs(mapped.x - target.m_WindowPos.x - 100.0f) < 0.001f);
    CHECK(std::fabs(mapped.y - target.m_WindowPos.y - 50.0f) < 0.001f);
}
