#include "test_harness.h"

#include "component.h"
#include "engine/canvas_system.h"
#include "engine/pixel_perfect_renderer.h"
#include "engine/scene_camera.h"
#include "entity.h"
#include "scene.h"

#include <memory>
#include <string>
#include <utility>

namespace
{
    int AddEntity(CScene& scene, const std::string& name, int parentId = -1)
    {
        CEntity entity(static_cast<int>(scene.m_vEntities.size()));
        entity.m_Name = name;
        entity.m_ParentId = parentId;
        scene.m_vEntities.push_back(std::move(entity));
        return static_cast<int>(scene.m_vEntities.size()) - 1;
    }

    template <typename TComponent> TComponent& AddComponent(CScene& scene, int entityIndex)
    {
        auto pComponent = std::make_shared<TComponent>();
        scene.m_vEntities[static_cast<size_t>(entityIndex)].GetComponents()->AddComponent(pComponent);
        return *pComponent;
    }

    int AddCamera(CScene& scene, const std::string& name, int display)
    {
        const int cameraIndex = AddEntity(scene, name);
        AddComponent<CCameraComponent>(scene, cameraIndex).m_TargetDisplay = display;
        return cameraIndex;
    }
} // anonymous

TEST(Displays, camera_is_chosen_by_display)
{
    CScene scene;
    const int secondDisplay = AddCamera(scene, "Second", 1);
    const int firstDisplay = AddCamera(scene, "First", 0);
    AddCamera(scene, "Spare", 0);

    CHECK(quark::CSceneCamera::FindActive(scene, 0) == firstDisplay);
    CHECK(quark::CSceneCamera::FindActive(scene, 1) == secondDisplay);
    CHECK(quark::CSceneCamera::FindActive(scene, 2) == -1);
    CHECK(quark::CSceneCamera::FindMain(scene) == firstDisplay);

    AddComponent<CPixelPerfectCameraComponent>(scene, secondDisplay);
    CHECK(quark::CPixelPerfectRenderer::FindActiveCamera(scene) == nullptr);
    CHECK(quark::CPixelPerfectRenderer::FindActiveCamera(scene, 1) != nullptr);
}

TEST(Displays, main_camera_falls_back_to_other_displays)
{
    CScene scene;
    const int onlyCamera = AddCamera(scene, "Only", 3);
    CHECK(quark::CSceneCamera::FindActive(scene, 0) == -1);
    CHECK(quark::CSceneCamera::FindMain(scene) == onlyCamera);
    scene.m_vEntities[static_cast<size_t>(onlyCamera)].GetCameraComponent()->m_Enabled = false;
    CHECK(quark::CSceneCamera::FindMain(scene) == -1);
}

TEST(Displays, camera_target_display_is_saved)
{
    CCameraComponent camera;
    camera.m_TargetDisplay = 2;
    nlohmann::json json;
    camera.Serialize(json);

    CCameraComponent loaded;
    loaded.Deserialize(json);
    CHECK(loaded.m_TargetDisplay == 2);

    json["target_display"] = 40;
    loaded.Deserialize(json);
    CHECK(loaded.m_TargetDisplay == quark::DISPLAY_COUNT - 1);

    CCameraComponent legacy;
    legacy.Deserialize(nlohmann::json::object());
    CHECK(legacy.m_TargetDisplay == 0);
}

TEST(Displays, canvas_reacts_only_on_its_display)
{
    CScene scene;
    const int canvasIndex = AddEntity(scene, "Canvas");
    CCanvasComponent& canvas = AddComponent<CCanvasComponent>(scene, canvasIndex);
    canvas.m_RenderMode = ECanvasRenderMode::SCREEN_SPACE_OVERLAY;
    canvas.m_TargetDisplay = 1;
    AddComponent<CGraphicRaycasterComponent>(scene, canvasIndex);
    const int imageIndex = AddEntity(scene, "Image", scene.m_vEntities[static_cast<size_t>(canvasIndex)].m_Id);
    AddComponent<CImageComponent>(scene, imageIndex);
    CUiRectTransformComponent& rect = AddComponent<CUiRectTransformComponent>(scene, imageIndex);
    rect.m_AnchorMin = { 0.0f, 0.0f };
    rect.m_AnchorMax = { 1.0f, 1.0f };
    rect.m_Size = { 0.0f, 0.0f };

    CHECK(!quark::ui::CCanvasSystem::HasCanvasOnDisplay(scene, 0));
    CHECK(quark::ui::CCanvasSystem::HasCanvasOnDisplay(scene, 1));

    quark::ui::CCanvasSystem& system = quark::ui::CCanvasSystem::Get();
    const quark::ui::SUiViewport viewport({ 0.0f, 0.0f }, { 800.0f, 600.0f });
    system.SetActiveDisplay(0);
    CHECK(!system.PickScreenSpaceUiElement(scene, viewport, { 400.0f, 300.0f }).m_Hit);
    system.SetActiveDisplay(1);
    CHECK(system.PickScreenSpaceUiElement(scene, viewport, { 400.0f, 300.0f }).m_Hit);
    system.SetActiveDisplay(0);

    const int cameraIndex = AddCamera(scene, "Camera", 4);
    canvas.m_RenderMode = ECanvasRenderMode::SCREEN_SPACE_CAMERA;
    canvas.m_RenderCameraEntityId = scene.m_vEntities[static_cast<size_t>(cameraIndex)].m_Id;
    CHECK(quark::ui::CCanvasSystem::GetCanvasDisplay(scene, canvas) == 4);
}
