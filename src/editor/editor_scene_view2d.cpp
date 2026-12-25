#include "editor/editor_scene_view2d.h"

#include "component.h"
#include "editor/editor_scene_picker.h"
#include "editor/editor_tilemap_brush.h"
#include "editor/editor_utils.h"
#include "engine/canvas_system.h"
#include "engine/light_2d_geometry.h"
#include "engine/physics2d_geometry.h"
#include "engine/sorted_renderer.h"
#include "engine/sprite_geometry.h"
#include "engine/sprite_system.h"
#include "engine/tilemap_geometry.h"
#include "engine/transform.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <optional>
#include <vector>

namespace
{
    constexpr float CAMERA_DISTANCE = 500.0f;
    constexpr float GRID_DEPTH = -490.0f;
    constexpr float MIN_ZOOM = 0.01f;
    constexpr float MAX_ZOOM = 2000.0f;
    constexpr float MIN_GRID_PIXELS = 12.0f;
    constexpr int GRID_MAJOR_STEP = 10;
    constexpr int CIRCLE_SEGMENTS = 48;
    constexpr int LIGHT_SEGMENTS = 48;
    constexpr Color LIGHT_COLOR = { 255, 220, 110, 255 };
    constexpr Color INNER_LIGHT_COLOR = { 255, 220, 110, 130 };
    constexpr float DIRECTION_RADIUS_PIXELS = 26.0f;
    constexpr float DIRECTION_LENGTH_PIXELS = 64.0f;
    constexpr float DIRECTION_HEAD_PIXELS = 8.0f;
    constexpr float FRAME_MARGIN = 1.2f;
    constexpr float MIN_FRAME_SIZE = 2.0f;
    constexpr float EMPTY_SCENE_SIZE = 12.0f;
    constexpr float CANVAS_BORDER_PIXELS = 6.0f;
    constexpr Color COLLIDER_COLOR = { 110, 230, 110, 255 };
    constexpr Color TRIGGER_COLOR = { 240, 200, 80, 255 };

    struct SFrameBounds
    {
        Vec2 m_Min = { FLT_MAX, FLT_MAX };
        Vec2 m_Max = { -FLT_MAX, -FLT_MAX };

        bool IsValid() const
        {
            return m_Min.x <= m_Max.x && m_Min.y <= m_Max.y;
        }

        void Add(const Vec3& point)
        {
            if (std::isfinite(point.x) && std::isfinite(point.y))
            {
                m_Min = { std::min(m_Min.x, point.x), std::min(m_Min.y, point.y) };
                m_Max = { std::max(m_Max.x, point.x), std::max(m_Max.y, point.y) };
            }
        }
    };

    void AppendGridLine(std::vector<ColoredVertex3D>& vVertices, const Vec2& low, const Vec2& high, Color color)
    {
        const std::array<Vec2, 4> aCorners = { low, Vec2{ high.x, low.y }, high, Vec2{ low.x, high.y } };
        for (const size_t corner : { 0, 1, 2, 0, 2, 3 })
        {
            vVertices.push_back({ { aCorners[corner].x, aCorners[corner].y, GRID_DEPTH }, { 0.5f, 0.5f }, color });
        }
    }

    float GameViewAspect(const CEditor& editor)
    {
        const ImVec2& size = editor.m_Ui.m_GameViewport.m_WindowSize;
        return size.x > 1.0f && size.y > 1.0f ? size.x / size.y : 16.0f / 9.0f;
    }

    void AddRectangle(SFrameBounds& bounds, const Mat4& world, const Vec2& halfSize)
    {
        for (const Vec2& corner :
             { Vec2{ -1.0f, -1.0f }, Vec2{ 1.0f, -1.0f }, Vec2{ 1.0f, 1.0f }, Vec2{ -1.0f, 1.0f } })
        {
            bounds.Add(Vec3(world * Vec3{ corner.x * halfSize.x, corner.y * halfSize.y, 0.0f }));
        }
    }

    bool AddCanvasElement(const CEditor& editor, int entityIndex, SFrameBounds& bounds)
    {
        const CScene& scene = editor.m_Scene;
        const CEntity& entity = scene.m_vEntities[static_cast<size_t>(entityIndex)];
        if (!entity.GetRectTransformComponent())
        {
            return false;
        }
        quark::ui::CCanvasSystem& canvasSystem = quark::ui::CCanvasSystem::Get();
        const int canvasIndex = canvasSystem.FindCanvasForEntity(scene, entityIndex);
        const CCanvasComponent* pCanvas =
            canvasIndex >= 0 ? scene.m_vEntities[static_cast<size_t>(canvasIndex)].GetCanvasComponent() : nullptr;
        if (!pCanvas)
        {
            return false;
        }
        const Vec2 canvasSize = { pCanvas->m_Width, pCanvas->m_Height };
        const Rectangle rect = canvasIndex == entityIndex
            ? Rectangle{ 0.0f, 0.0f, canvasSize.x, canvasSize.y }
            : canvasSystem.ComputeElementCanvasRect(scene, entityIndex, canvasSize);
        const Vec3 origin = { rect.x - canvasSize.x * 0.5f, rect.y - canvasSize.y * 0.5f, 0.0f };
        bounds.Add(origin);
        bounds.Add(origin + Vec3{ rect.width, rect.height, 0.0f });
        return true;
    }

    void AddEntity(const CEditor& editor, int entityIndex, SFrameBounds& bounds)
    {
        const CScene& scene = editor.m_Scene;
        const CEntity& entity = scene.m_vEntities[static_cast<size_t>(entityIndex)];
        if (AddCanvasElement(editor, entityIndex, bounds) || !entity.GetTransformComponent())
        {
            return;
        }
        const Mat4 world = quark::ComposeWorld(scene, entityIndex);
        bounds.Add({ world.m[12], world.m[13], 0.0f });
        if (const CSpriteRendererComponent* pRenderer = entity.Get<CSpriteRendererComponent>())
        {
            const quark::SSprite sprite = quark::CSpriteSystem::Get().GetSprite(*pRenderer);
            if (sprite.m_IsValid)
            {
                for (const Vec3& corner :
                     quark::sprites::WorldCorners(sprite, pRenderer->m_FlipX, pRenderer->m_FlipY, world))
                {
                    bounds.Add(corner);
                }
            }
        }
        if (const CTilemapComponent* pTilemap = entity.Get<CTilemapComponent>())
        {
            if (const auto rect = quark::tilemaps::ComputeBounds(pTilemap->m_Tiles))
            {
                for (const Vec3& corner :
                     quark::tilemaps::RectCorners(*rect, pTilemap->m_CellSize, { 0.0f, 0.0f }, world))
                {
                    bounds.Add(corner);
                }
            }
        }
        if (const CMeshComponent* pMesh = entity.GetMeshComponent();
            pMesh && pMesh->m_Enabled && HasValidModelData(pMesh->m_Model))
        {
            const BoundingBox box = GetModelBoundingBox(pMesh->m_Model);
            const Mat4 meshWorld = quark::ComposeMeshWorld(scene, entity);
            for (int corner = 0; corner < 8; ++corner)
            {
                bounds.Add(
                    Vec3(meshWorld *
                         Vec3{ (corner & 1) != 0 ? box.max.x : box.min.x, (corner & 2) != 0 ? box.max.y : box.min.y,
                               (corner & 4) != 0 ? box.max.z : box.min.z }));
            }
        }
        if (const CCameraComponent* pCamera = entity.GetCameraComponent();
            pCamera && pCamera->m_Enabled && pCamera->IsOrthographic())
        {
            AddRectangle(bounds, world,
                         { pCamera->m_OrthographicSize * GameViewAspect(editor), pCamera->m_OrthographicSize });
        }
    }

    bool Frame(CEditor& editor, const SFrameBounds& bounds)
    {
        const ImVec2& viewportSize = editor.m_Ui.m_Viewport.m_WindowSize;
        if (!bounds.IsValid() || viewportSize.x <= 1.0f || viewportSize.y <= 1.0f)
        {
            return false;
        }
        const Vec2 size = bounds.m_Max - bounds.m_Min;
        editor.m_Scene2DPan = { (bounds.m_Min.x + bounds.m_Max.x) * 0.5f, -(bounds.m_Min.y + bounds.m_Max.y) * 0.5f };
        editor.m_Scene2DZoom = std::clamp(std::min(viewportSize.x / (std::max(size.x, MIN_FRAME_SIZE) * FRAME_MARGIN),
                                                   viewportSize.y / (std::max(size.y, MIN_FRAME_SIZE) * FRAME_MARGIN)),
                                          MIN_ZOOM, MAX_ZOOM);
        editor.RequestSceneRedraw();
        return true;
    }

    void FrameInitially(CEditor& editor)
    {
        SFrameBounds bounds;
        if (editor.m_BuildSettings.m_Mode == EProjectMode::MODE_3D)
        {
            for (int i = 0; i < static_cast<int>(editor.m_Scene.m_vEntities.size()); ++i)
            {
                const CCanvasComponent* pCanvas =
                    editor.m_Scene.m_vEntities[static_cast<size_t>(i)].GetCanvasComponent();
                if (pCanvas && pCanvas->m_Enabled)
                {
                    AddCanvasElement(editor, i, bounds);
                }
            }
        }
        if (!bounds.IsValid())
        {
            for (int i = 0; i < static_cast<int>(editor.m_Scene.m_vEntities.size()); ++i)
            {
                if (!editor.m_Scene.m_vEntities[static_cast<size_t>(i)].GetRectTransformComponent())
                {
                    AddEntity(editor, i, bounds);
                }
            }
        }
        if (!bounds.IsValid())
        {
            bounds.Add({ -EMPTY_SCENE_SIZE * 0.5f, -EMPTY_SCENE_SIZE * 0.5f, 0.0f });
            bounds.Add({ EMPTY_SCENE_SIZE * 0.5f, EMPTY_SCENE_SIZE * 0.5f, 0.0f });
        }
        if (Frame(editor, bounds))
        {
            const ImVec2& viewportSize = editor.m_Ui.m_Viewport.m_WindowSize;
            editor.m_Scene2DFramedSize = { viewportSize.x, viewportSize.y };
        }
    }

    Vec2 MouseFromCenter(const CViewportState& viewport)
    {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        return { mouse.x - viewport.m_WindowPos.x - viewport.m_WindowSize.x * 0.5f,
                 mouse.y - viewport.m_WindowPos.y - viewport.m_WindowSize.y * 0.5f };
    }

    bool HasVisibleElement(const CEntity& entity)
    {
        return entity.Get<CTextComponent>() || entity.Get<CImageComponent>() || entity.Get<CPanelComponent>() ||
            entity.Get<CProgressBarComponent>() || entity.Get<CScrollViewComponent>();
    }

    int PickCanvasElement(const CEditor& editor, const Vec2& point)
    {
        for (int i = static_cast<int>(editor.m_Scene.m_vEntities.size()) - 1; i >= 0; --i)
        {
            const CEntity& entity = editor.m_Scene.m_vEntities[static_cast<size_t>(i)];
            const CUiRectTransformComponent* pRect = entity.GetRectTransformComponent();
            SFrameBounds bounds;
            if (!pRect || !pRect->m_Enabled || entity.GetCanvasComponent() || !HasVisibleElement(entity) ||
                quark::ui::CCanvasSystem::Get().IsHiddenElement(editor.m_Scene, i, editor.m_Scene.m_Selected) ||
                !AddCanvasElement(editor, i, bounds))
            {
                continue;
            }
            if (point.x >= bounds.m_Min.x && point.x <= bounds.m_Max.x && point.y >= bounds.m_Min.y &&
                point.y <= bounds.m_Max.y)
            {
                return i;
            }
        }
        return -1;
    }

    int PickCanvasBorder(const CEditor& editor, const Vec2& point)
    {
        const float margin = CANVAS_BORDER_PIXELS / editor.m_Scene2DZoom;
        for (int i = static_cast<int>(editor.m_Scene.m_vEntities.size()) - 1; i >= 0; --i)
        {
            const CCanvasComponent* pCanvas = editor.m_Scene.m_vEntities[static_cast<size_t>(i)].GetCanvasComponent();
            if (!pCanvas || !pCanvas->m_Enabled)
            {
                continue;
            }
            const float distance =
                std::max(std::fabs(point.x) - pCanvas->m_Width * 0.5f, std::fabs(point.y) - pCanvas->m_Height * 0.5f);
            if (std::fabs(distance) <= margin)
            {
                return i;
            }
        }
        return -1;
    }

    bool RaycastTilemap(const CScene& scene, int entityIndex, const Ray& ray, float& outDistance)
    {
        const CTilemapComponent* pTilemap =
            scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CTilemapComponent>();
        float distance = FLT_MAX;
        const std::optional<Vec2> local =
            quark::tilemaps::RayToLocal(ray, quark::ComposeWorld(scene, entityIndex), &distance);
        if (!pTilemap || !local || !pTilemap->FindTile(quark::tilemaps::CellFromLocal(*local, pTilemap->m_CellSize)))
        {
            return false;
        }
        outDistance = distance;
        return true;
    }

    int PickWorldEntity(const CEditor& editor, const Camera3D& camera)
    {
        const CScene& scene = editor.m_Scene;
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const Ray ray = CScenePicker::ScreenToWorldRay(editor.m_Ui.m_Viewport, { mouse.x, mouse.y }, camera);
        const std::uint32_t visibleLayers = editor.m_Preferences.m_SceneVisibleLayers;

        int pickedIndex = -1;
        float pickedDistance = FLT_MAX;
        const std::vector<quark::SSortedItem> vItems = quark::CSortedRenderer::Collect(scene, camera, visibleLayers);
        for (auto it = vItems.rbegin(); it != vItems.rend() && pickedIndex < 0; ++it)
        {
            const CEntity& entity = scene.m_vEntities[static_cast<size_t>(it->m_EntityIndex)];
            if (it->m_pSprite && CScenePicker::RaycastSprite(scene, entity, ray, pickedDistance))
            {
                pickedIndex = it->m_EntityIndex;
            }
            else if (it->m_pTilemap && RaycastTilemap(scene, it->m_EntityIndex, ray, pickedDistance))
            {
                pickedIndex = it->m_EntityIndex;
            }
        }
        pickedDistance = pickedIndex >= 0 ? pickedDistance : FLT_MAX;
        for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
        {
            const CEntity& entity = scene.m_vEntities[static_cast<size_t>(i)];
            const bool isHidden =
                entity.m_Layer >= 0 && entity.m_Layer < 32 && (visibleLayers >> entity.m_Layer & 1u) == 0;
            float distance = FLT_MAX;
            if (!isHidden && entity.GetMeshComponent() && CScenePicker::RaycastEntity(scene, entity, ray, distance) &&
                distance < pickedDistance)
            {
                pickedDistance = distance;
                pickedIndex = i;
            }
        }
        return pickedIndex;
    }

    void DrawClosedLine(const std::vector<Vec3>& vPoints, Color color)
    {
        for (size_t i = 0; i < vPoints.size(); ++i)
        {
            DrawLine3D(vPoints[i], vPoints[(i + 1) % vPoints.size()], color);
        }
    }

    void DrawTilemapSelection(const CEditor& editor, int entityIndex, const Mat4& world, Color selectionColor)
    {
        const CEntity& entity = editor.m_Scene.m_vEntities[static_cast<size_t>(entityIndex)];
        const CTilemapComponent* pTilemap = entity.Get<CTilemapComponent>();
        if (!pTilemap)
        {
            return;
        }
        const auto bounds = quark::tilemaps::ComputeBounds(pTilemap->m_Tiles);
        if (bounds && pTilemap->m_Enabled && editor.m_Preferences.m_ShowSelectionVisualization)
        {
            const auto aCorners = quark::tilemaps::RectCorners(*bounds, pTilemap->m_CellSize, { 0.0f, 0.0f }, world);
            DrawClosedLine({ aCorners.begin(), aCorners.end() }, selectionColor);
        }
        const CTilemapCollider2DComponent* pCollider = entity.Get<CTilemapCollider2DComponent>();
        if (!pCollider || !pCollider->m_Enabled)
        {
            return;
        }
        for (const quark::tilemaps::SCellRect& rect : quark::tilemaps::MergeCells(pTilemap->m_Tiles))
        {
            const auto aCorners = quark::tilemaps::RectCorners(rect, pTilemap->m_CellSize, pCollider->m_Offset, world);
            DrawClosedLine({ aCorners.begin(), aCorners.end() },
                           pCollider->m_IsTrigger ? TRIGGER_COLOR : COLLIDER_COLOR);
        }
    }

    std::vector<Vec3> MakeLightArc(const quark::SLightFrame2D& frame, float radius, float angle, bool fromCenter)
    {
        std::vector<Vec3> vPoints;
        if (fromCenter)
        {
            vPoints.push_back(frame.m_Center);
        }
        const float scale = radius / frame.m_Radius;
        for (int i = 0; i <= LIGHT_SEGMENTS; ++i)
        {
            const float current = (static_cast<float>(i) / static_cast<float>(LIGHT_SEGMENTS) - 0.5f) * angle * DEG2RAD;
            vPoints.push_back(frame.ToWorld({ std::sin(current) * scale, std::cos(current) * scale }));
        }
        return vPoints;
    }

    void DrawLightDirection(quark::SLightFrame2D frame, float unitsPerPixel)
    {
        frame.m_Radius = unitsPerPixel;
        DrawClosedLine(MakeLightArc(frame, DIRECTION_RADIUS_PIXELS * unitsPerPixel, quark::lights_2d::MAX_ANGLE, false),
                       LIGHT_COLOR);
        for (const float side : { -1.0f, 0.0f, 1.0f })
        {
            const float x = side * DIRECTION_RADIUS_PIXELS * 0.7f;
            const float start = std::sqrt(DIRECTION_RADIUS_PIXELS * DIRECTION_RADIUS_PIXELS - x * x);
            const float end = DIRECTION_RADIUS_PIXELS + DIRECTION_LENGTH_PIXELS;
            const Vec3 tip = frame.ToWorld({ x, end });
            DrawLine3D(frame.ToWorld({ x, start }), tip, LIGHT_COLOR);
            DrawLine3D(tip, frame.ToWorld({ x - DIRECTION_HEAD_PIXELS * 0.6f, end - DIRECTION_HEAD_PIXELS }),
                       LIGHT_COLOR);
            DrawLine3D(tip, frame.ToWorld({ x + DIRECTION_HEAD_PIXELS * 0.6f, end - DIRECTION_HEAD_PIXELS }),
                       LIGHT_COLOR);
        }
    }

    void DrawLightShape(const CLight2DComponent& light, const Mat4& world, float unitsPerPixel)
    {
        if (!light.m_Enabled || light.m_Type == ELight2DType::GLOBAL)
        {
            return;
        }
        const quark::SLightFrame2D frame = quark::lights_2d::MakeFrame(light, world);
        if (light.m_Type == ELight2DType::DIRECTIONAL)
        {
            DrawLightDirection(frame, unitsPerPixel);
            return;
        }
        const bool isSpot = light.m_Type == ELight2DType::SPOT && light.m_OuterAngle < quark::lights_2d::MAX_ANGLE;
        const float outerAngle = isSpot ? light.m_OuterAngle : quark::lights_2d::MAX_ANGLE;
        DrawClosedLine(MakeLightArc(frame, light.m_OuterRadius, outerAngle, isSpot), LIGHT_COLOR);
        if (light.m_InnerRadius > 0.0f)
        {
            DrawClosedLine(MakeLightArc(frame, light.m_InnerRadius, outerAngle, isSpot), INNER_LIGHT_COLOR);
        }
        if (isSpot && light.m_InnerAngle > 0.0f)
        {
            DrawClosedLine(MakeLightArc(frame, light.m_OuterRadius, light.m_InnerAngle, true), INNER_LIGHT_COLOR);
        }
    }
} // anonymous

void CSceneView2D::Update(CEditor& editor, Camera3D& camera)
{
    const CViewportState& viewport = editor.m_Ui.m_Viewport;
    if (editor.m_Scene2DFramePending &&
        (viewport.m_WindowSize.x != editor.m_Scene2DFramedSize.x ||
         viewport.m_WindowSize.y != editor.m_Scene2DFramedSize.y))
    {
        FrameInitially(editor);
    }
    if (viewport.m_Hovered)
    {
        const float wheel = GetMouseWheelMove();
        if (std::fabs(wheel) > 0.001f)
        {
            editor.m_Scene2DFramePending = false;
            const Vec2 mouse = MouseFromCenter(viewport);
            const Vec2 anchor = editor.m_Scene2DPan + mouse * (1.0f / editor.m_Scene2DZoom);
            editor.m_Scene2DZoom = std::clamp(editor.m_Scene2DZoom * std::pow(1.1f, wheel), MIN_ZOOM, MAX_ZOOM);
            editor.m_Scene2DPan = anchor - mouse * (1.0f / editor.m_Scene2DZoom);
        }
        if (IsMouseButtonDown(MOUSE_BUTTON_MIDDLE) || IsMouseButtonDown(MOUSE_BUTTON_RIGHT))
        {
            editor.m_Scene2DFramePending = false;
            editor.m_Scene2DPan = editor.m_Scene2DPan - GetMouseDelta() * (1.0f / editor.m_Scene2DZoom);
        }
    }
    const Vec3 target = { editor.m_Scene2DPan.x, -editor.m_Scene2DPan.y, 0.0f };
    camera.position = target + Vec3{ 0.0f, 0.0f, CAMERA_DISTANCE };
    camera.target = target;
    camera.up = { 0.0f, 1.0f, 0.0f };
    camera.fovy = std::max(1.0f, viewport.m_WindowSize.y) / editor.m_Scene2DZoom;
    camera.projection = CAMERA_ORTHOGRAPHIC;
}

void CSceneView2D::FrameSelection(CEditor& editor)
{
    SFrameBounds bounds;
    for (int i = 0; i < static_cast<int>(editor.m_Scene.m_vEntities.size()); ++i)
    {
        if (editor.m_Scene.IsSelected(i))
        {
            AddEntity(editor, i, bounds);
        }
    }
    if (Frame(editor, bounds))
    {
        editor.m_Scene2DFramePending = false;
    }
}

void CSceneView2D::CenterOn(CEditor& editor, const Vec3& position)
{
    editor.m_Scene2DFramePending = false;
    editor.m_Scene2DPan = { position.x, -position.y };
    editor.RequestSceneRedraw();
}

Vec3 CSceneView2D::GetDropPosition(const CEditor& editor, const Camera3D& camera)
{
    if (!editor.m_Scene2DMode)
    {
        return GetSceneDropPosition(camera);
    }
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const Ray ray = CScenePicker::ScreenToWorldRay(editor.m_Ui.m_Viewport, { mouse.x, mouse.y }, camera);
    return { ray.position.x, ray.position.y, 0.0f };
}

int CSceneView2D::PickEntity(const CEditor& editor, const Camera3D& camera)
{
    const Vec2 pan = editor.m_Scene2DPan + MouseFromCenter(editor.m_Ui.m_Viewport) * (1.0f / editor.m_Scene2DZoom);
    const Vec2 point = { pan.x, -pan.y };
    const int elementIndex = PickCanvasElement(editor, point);
    if (elementIndex >= 0)
    {
        return elementIndex;
    }
    const int entityIndex = PickWorldEntity(editor, camera);
    return entityIndex >= 0 ? entityIndex : PickCanvasBorder(editor, point);
}

void CSceneView2D::DrawGrid(const CEditor& editor)
{
    const ImVec2& viewportSize = editor.m_Ui.m_Viewport.m_WindowSize;
    const float zoom = editor.m_Scene2DZoom;
    const Vec2 center = { editor.m_Scene2DPan.x, -editor.m_Scene2DPan.y };
    const Vec2 half = { viewportSize.x * 0.5f / zoom, viewportSize.y * 0.5f / zoom };
    const float step = std::pow(10.0f, std::ceil(std::log10(MIN_GRID_PIXELS / zoom)));
    const float fade = std::clamp(step * zoom / (MIN_GRID_PIXELS * 10.0f), 0.0f, 1.0f);
    const auto lineColor = [fade](long long index)
    {
        const float alpha = index % GRID_MAJOR_STEP == 0 ? 90.0f : 15.0f + 60.0f * fade;
        return Color{ 150, 150, 160, static_cast<unsigned char>(alpha) };
    };
    const Vec2 low = center - half;
    const Vec2 high = center + half;
    const float thickness = 0.5f / zoom;
    std::vector<ColoredVertex3D> vVertices;
    const auto addVertical = [&](float x, Color color)
    {
        AppendGridLine(vVertices, { x - thickness, low.y }, { x + thickness, high.y }, color);
    };
    const auto addHorizontal = [&](float y, Color color)
    {
        AppendGridLine(vVertices, { low.x, y - thickness }, { high.x, y + thickness }, color);
    };
    if (editor.m_Preferences.m_ShowGrid)
    {
        for (long long i = std::llround(std::floor(low.x / step)); i <= std::llround(std::ceil(high.x / step)); ++i)
        {
            addVertical(static_cast<float>(i) * step, lineColor(i));
        }
        for (long long i = std::llround(std::floor(low.y / step)); i <= std::llround(std::ceil(high.y / step)); ++i)
        {
            addHorizontal(static_cast<float>(i) * step, lineColor(i));
        }
    }
    if (editor.m_Preferences.m_ShowAxes)
    {
        addHorizontal(0.0f, Color{ 220, 70, 70, 200 });
        addVertical(0.0f, Color{ 90, 200, 90, 200 });
    }
    if (vVertices.empty())
    {
        return;
    }
    const quark::SSprite fill = quark::CSpriteSystem::Get().GetSprite(quark::CSpriteSystem::BUILTIN_SPRITES[0], 0);
    BeginBlendMode(BLEND_ALPHA);
    DrawTexturedTriangles3D(fill.m_Texture, vVertices.data(), static_cast<int>(vVertices.size()));
    EndBlendMode();
}

void CSceneView2D::DrawSelection(const CEditor& editor)
{
    const CScene& scene = editor.m_Scene;
    for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
    {
        if (!scene.IsSelected(i))
        {
            continue;
        }
        const CEntity& entity = scene.m_vEntities[static_cast<size_t>(i)];
        const Mat4 world = quark::ComposeWorld(scene, i);
        const Color selectionColor = { static_cast<unsigned char>(editor.m_Preferences.m_SelectionRed),
                                       static_cast<unsigned char>(editor.m_Preferences.m_SelectionGreen),
                                       static_cast<unsigned char>(editor.m_Preferences.m_SelectionBlue),
                                       static_cast<unsigned char>(i == scene.m_Selected ? 255 : 150) };
        const CSpriteRendererComponent* pRenderer = entity.Get<CSpriteRendererComponent>();
        if (pRenderer && pRenderer->m_Enabled && editor.m_Preferences.m_ShowSelectionVisualization)
        {
            const quark::SSprite sprite = quark::CSpriteSystem::Get().GetSprite(*pRenderer);
            if (sprite.m_IsValid)
            {
                const auto aCorners =
                    quark::sprites::WorldCorners(sprite, pRenderer->m_FlipX, pRenderer->m_FlipY, world);
                DrawClosedLine({ aCorners.begin(), aCorners.end() }, selectionColor);
            }
        }
        DrawTilemapSelection(editor, i, world, selectionColor);
        if (const CLight2DComponent* pLight = entity.Get<CLight2DComponent>())
        {
            DrawLightShape(*pLight, world, 1.0f / editor.m_Scene2DZoom);
        }
        const CCollider2DComponent* apColliders[] = { entity.Get<CBoxCollider2DComponent>(),
                                                      entity.Get<CCircleCollider2DComponent>() };
        for (const CCollider2DComponent* pCollider : apColliders)
        {
            if (!pCollider || !pCollider->m_Enabled)
            {
                continue;
            }
            const quark::physics2d::SShape shape = quark::physics2d::MakeShape(*pCollider, world);
            std::vector<Vec3> vPoints;
            for (int point = 0; point < (shape.m_PointCount == 1 ? CIRCLE_SEGMENTS : shape.m_PointCount); ++point)
            {
                const float angle = static_cast<float>(point) * 2.0f * PI / static_cast<float>(CIRCLE_SEGMENTS);
                const Vec2 position = shape.m_PointCount == 1
                    ? shape.m_aPoints[0] + quark::physics2d::Rotate({ shape.m_Radius, 0.0f }, angle)
                    : shape.m_aPoints[static_cast<size_t>(point)];
                vPoints.push_back({ position.x, position.y, world.m[14] });
            }
            DrawClosedLine(vPoints, pCollider->m_IsTrigger ? TRIGGER_COLOR : COLLIDER_COLOR);
        }
    }
    CTilemapBrush::Draw(editor);
}
