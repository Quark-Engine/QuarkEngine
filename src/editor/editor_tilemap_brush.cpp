#include "editor/editor_tilemap_brush.h"

#include "component.h"
#include "editor/editor_scene_picker.h"
#include "engine/sprite_system.h"
#include "engine/tilemap_geometry.h"
#include "engine/tilemap_rules.h"
#include "engine/transform.h"
#include "entity.h"
#include "scene.h"

#include "imgui.h"

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <vector>

namespace
{
    constexpr long long MAX_BOX_CELLS = 250000;
    constexpr int MAX_LINE_CELLS = 4096;
    constexpr float PREVIEW_DEPTH = 0.01f;
    constexpr unsigned char PREVIEW_ALPHA = 150;
    constexpr Color HOVER_COLOR = { 255, 255, 255, 230 };
    constexpr Color ERASE_COLOR = { 255, 90, 90, 230 };

    int FindEditedEntity(const CEditor& editor)
    {
        const STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
        const CScene& scene = editor.m_Scene;
        if (state.m_Tool == ETilemapTool::NONE || !editor.m_Scene2DMode || editor.m_IsPlaying || scene.m_Selected < 0 ||
            scene.m_Selected >= static_cast<int>(scene.m_vEntities.size()))
        {
            return -1;
        }
        const CEntity& entity = scene.m_vEntities[static_cast<size_t>(scene.m_Selected)];
        const CTilemapComponent* pTilemap = entity.Get<CTilemapComponent>();
        return entity.m_Id == state.m_EntityId && pTilemap && pTilemap->m_Enabled && entity.GetTransformComponent()
            ? scene.m_Selected
            : -1;
    }

    bool IsErasing(const STilemapEditState& state)
    {
        const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        return state.m_Tool == ETilemapTool::ERASE || (shift && state.m_Tool != ETilemapTool::PICK);
    }

    void ApplyTile(CEditor& editor, CTilemapComponent& tilemap, const quark::STileCoord& cell,
                   const std::optional<quark::STile>& tile)
    {
        const quark::STile* pExisting = tilemap.FindTile(quark::tilemaps::ClampCell(cell));
        if (tile ? (pExisting && pExisting->IsSameKind(*tile)) || !tilemap.IsValidTile(*tile) : !pExisting)
        {
            return;
        }
        STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
        if (!state.m_StrokeSaved)
        {
            editor.SaveSelectionState();
            state.m_StrokeSaved = true;
        }
        if (tile)
        {
            tilemap.SetTile(cell, *tile);
        }
        else
        {
            tilemap.EraseTile(cell);
        }
        editor.m_SceneDirty = true;
        editor.RequestSceneRedraw();
    }

    void FillBox(CEditor& editor, CTilemapComponent& tilemap, const quark::STileCoord& first,
                 const quark::STileCoord& second, const std::optional<quark::STile>& tile)
    {
        const int minX = std::min(first.m_X, second.m_X);
        const int maxX = std::max(first.m_X, second.m_X);
        const int minY = std::min(first.m_Y, second.m_Y);
        const int maxY = std::max(first.m_Y, second.m_Y);
        const long long count = (static_cast<long long>(maxX) - minX + 1) * (static_cast<long long>(maxY) - minY + 1);
        if (count > MAX_BOX_CELLS)
        {
            return;
        }
        for (int y = minY; y <= maxY; ++y)
        {
            for (int x = minX; x <= maxX; ++x)
            {
                ApplyTile(editor, tilemap, { x, y }, tile);
            }
        }
    }

    void FloodFill(CEditor& editor, CTilemapComponent& tilemap, const quark::STileCoord& start,
                   const std::optional<quark::STile>& tile)
    {
        const auto bounds = quark::tilemaps::ComputeBounds(tilemap.m_Tiles);
        if (!bounds || !bounds->Contains(start))
        {
            ApplyTile(editor, tilemap, start, tile);
            return;
        }
        for (const quark::STileCoord& cell :
             quark::tilemaps::FloodFillCells(tilemap.m_Tiles, start, *bounds, static_cast<size_t>(MAX_BOX_CELLS)))
        {
            ApplyTile(editor, tilemap, cell, tile);
        }
    }

    void DrawRect(const quark::tilemaps::SCellRect& rect, const CTilemapComponent& tilemap, const Mat4& world,
                  Color color)
    {
        const auto aCorners = quark::tilemaps::RectCorners(rect, tilemap.m_CellSize, { 0.0f, 0.0f }, world);
        for (size_t i = 0; i < aCorners.size(); ++i)
        {
            DrawLine3D(aCorners[i], aCorners[(i + 1) % aCorners.size()], color);
        }
    }
} // anonymous

CTilemapComponent* CTilemapBrush::FindEditedTilemap(CEditor& editor, int& outEntityIndex)
{
    outEntityIndex = FindEditedEntity(editor);
    return outEntityIndex >= 0
        ? editor.m_Scene.m_vEntities[static_cast<size_t>(outEntityIndex)].Get<CTilemapComponent>()
        : nullptr;
}

bool CTilemapBrush::IsActive(CEditor& editor)
{
    return FindEditedEntity(editor) >= 0;
}

void CTilemapBrush::Start(CEditor& editor, const CEntity& entity, ETilemapTool tool)
{
    STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
    state.m_Tool = tool;
    state.m_EntityId = entity.m_Id;
    state.m_Stroking = false;
    state.m_HasHover = false;
    editor.RequestSceneRedraw();
}

void CTilemapBrush::Stop(CEditor& editor)
{
    STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
    state.m_Tool = ETilemapTool::NONE;
    state.m_EntityId = -1;
    state.m_Stroking = false;
    state.m_HasHover = false;
    editor.RequestSceneRedraw();
}

quark::SSprite CTilemapBrush::GetTileSprite(const CTilemapComponent& tilemap, const quark::STileSprite& sprite)
{
    if (sprite.m_Tileset < 0 || sprite.m_Tileset >= static_cast<int>(tilemap.m_vTilesets.size()))
    {
        return {};
    }
    const std::string& path = tilemap.m_vTilesets[static_cast<size_t>(sprite.m_Tileset)];
    if (sprite.m_Sprite < 0 || sprite.m_Sprite >= quark::CSpriteSystem::Get().GetSpriteCount(path))
    {
        return {};
    }
    return quark::CSpriteSystem::Get().GetSprite(path, sprite.m_Sprite);
}

std::optional<quark::STile> CTilemapBrush::GetBrush(const CEditor& editor, const CTilemapComponent& tilemap)
{
    quark::STile brush = editor.m_Ui.m_TilemapEdit.m_Brush;
    if (!brush.IsRuleTile() && brush.m_Sprite.m_Tileset >= 0 &&
        brush.m_Sprite.m_Tileset < static_cast<int>(tilemap.m_vTilesets.size()))
    {
        const int spriteCount = quark::CSpriteSystem::Get().GetSpriteCount(
            tilemap.m_vTilesets[static_cast<size_t>(brush.m_Sprite.m_Tileset)]);
        if (spriteCount <= 0)
        {
            return std::nullopt;
        }
        brush.m_Sprite.m_Sprite = std::clamp(brush.m_Sprite.m_Sprite, 0, spriteCount - 1);
    }
    return tilemap.IsValidTile(brush) ? std::optional<quark::STile>(brush) : std::nullopt;
}

void CTilemapBrush::Update(CEditor& editor, const Camera3D& camera)
{
    STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
    int entityIndex = -1;
    CTilemapComponent* pTilemap = FindEditedTilemap(editor, entityIndex);
    if (!pTilemap)
    {
        if (state.m_Tool != ETilemapTool::NONE)
        {
            Stop(editor);
        }
        return;
    }
    const CViewportState& viewport = editor.m_Ui.m_Viewport;
    if (viewport.m_Hovered && IsKeyPressed(KEY_ESCAPE))
    {
        Stop(editor);
        return;
    }
    if (viewport.m_Hovered && !state.m_Brush.IsRuleTile())
    {
        const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        int& transform = state.m_Brush.m_Sprite.m_Transform;
        if (IsKeyPressed(KEY_LEFT_BRACKET))
        {
            transform = shift ? quark::tilemaps::FlipTransform(transform, true)
                              : quark::tilemaps::RotateTransform(transform, 1);
            editor.RequestSceneRedraw();
        }
        if (IsKeyPressed(KEY_RIGHT_BRACKET))
        {
            transform = shift ? quark::tilemaps::FlipTransform(transform, false)
                              : quark::tilemaps::RotateTransform(transform, -1);
            editor.RequestSceneRedraw();
        }
    }
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const Ray ray = CScenePicker::ScreenToWorldRay(viewport, { mouse.x, mouse.y }, camera);
    const Mat4 world = quark::ComposeWorld(editor.m_Scene, entityIndex);
    const std::optional<Vec2> local = quark::tilemaps::RayToLocal(ray, world);
    const bool wasHovering = state.m_HasHover;
    const quark::STileCoord previousHover = state.m_HoverCell;
    state.m_HasHover = viewport.m_Hovered && local.has_value();
    if (local)
    {
        state.m_HoverCell = quark::tilemaps::CellFromLocal(*local, pTilemap->m_CellSize);
    }
    if (wasHovering != state.m_HasHover || previousHover != state.m_HoverCell)
    {
        editor.RequestSceneRedraw();
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
    {
        state.m_Stroking = false;
    }
    if (state.m_HasHover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        if (state.m_Tool == ETilemapTool::PICK)
        {
            if (const quark::STile* pTile = pTilemap->FindTile(state.m_HoverCell))
            {
                state.m_Brush = *pTile;
                state.m_PaletteSource =
                    pTile->IsRuleTile() ? static_cast<int>(pTilemap->m_vTilesets.size()) : pTile->m_Sprite.m_Tileset;
                state.m_Tool = ETilemapTool::PAINT;
            }
            return;
        }
        state.m_Stroking = true;
        state.m_StrokeSaved = false;
        state.m_StrokeErases = IsErasing(state);
        state.m_LastCell = state.m_HoverCell;
        state.m_BoxStart = state.m_HoverCell;
    }
    if (!state.m_Stroking || !local)
    {
        return;
    }
    const std::optional<quark::STile> brush = GetBrush(editor, *pTilemap);
    if (!state.m_StrokeErases && !brush)
    {
        return;
    }
    const std::optional<quark::STile> tile = state.m_StrokeErases ? std::nullopt : brush;
    if (state.m_Tool == ETilemapTool::FILL)
    {
        FloodFill(editor, *pTilemap, state.m_HoverCell, tile);
        state.m_Stroking = false;
        return;
    }
    if (state.m_Tool == ETilemapTool::BOX)
    {
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
        {
            FillBox(editor, *pTilemap, state.m_BoxStart, state.m_HoverCell, tile);
            state.m_Stroking = false;
        }
        return;
    }
    if (std::max(std::abs(state.m_HoverCell.m_X - state.m_LastCell.m_X),
                 std::abs(state.m_HoverCell.m_Y - state.m_LastCell.m_Y)) > MAX_LINE_CELLS)
    {
        state.m_LastCell = state.m_HoverCell;
    }
    for (const quark::STileCoord& cell : quark::tilemaps::LineCells(state.m_LastCell, state.m_HoverCell))
    {
        ApplyTile(editor, *pTilemap, cell, tile);
    }
    state.m_LastCell = state.m_HoverCell;
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
    {
        state.m_Stroking = false;
    }
}

void CTilemapBrush::Draw(const CEditor& editor)
{
    const int entityIndex = FindEditedEntity(editor);
    const STilemapEditState& state = editor.m_Ui.m_TilemapEdit;
    if (entityIndex < 0 || !state.m_HasHover)
    {
        return;
    }
    const CTilemapComponent& tilemap =
        *editor.m_Scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CTilemapComponent>();
    const Mat4 world = quark::ComposeWorld(editor.m_Scene, entityIndex);
    const quark::STileCoord& hover = state.m_HoverCell;
    quark::tilemaps::SCellRect rect = { hover.m_X, hover.m_Y, hover.m_X + 1, hover.m_Y + 1 };
    if (state.m_Tool == ETilemapTool::BOX && state.m_Stroking)
    {
        rect = { std::min(hover.m_X, state.m_BoxStart.m_X), std::min(hover.m_Y, state.m_BoxStart.m_Y),
                 std::max(hover.m_X, state.m_BoxStart.m_X) + 1, std::max(hover.m_Y, state.m_BoxStart.m_Y) + 1 };
    }
    const bool erasing = state.m_Stroking ? state.m_StrokeErases : IsErasing(state);
    const std::optional<quark::STile> brush = GetBrush(editor, tilemap);
    const long long area =
        (static_cast<long long>(rect.m_MaxX) - rect.m_MinX) * (static_cast<long long>(rect.m_MaxY) - rect.m_MinY);
    if (!erasing && state.m_Tool != ETilemapTool::PICK && brush && area <= MAX_BOX_CELLS)
    {
        Mat4 previewWorld = world;
        previewWorld.m[14] += PREVIEW_DEPTH;
        const Color color = { tilemap.m_Color.r, tilemap.m_Color.g, tilemap.m_Color.b,
                              static_cast<unsigned char>(tilemap.m_Color.a * PREVIEW_ALPHA / 255) };
        std::vector<ColoredVertex3D> vVertices;
        Texture2D texture = {};
        BeginBlendMode(BLEND_ALPHA);
        for (int y = rect.m_MinY; y < rect.m_MaxY; ++y)
        {
            for (int x = rect.m_MinX; x < rect.m_MaxX; ++x)
            {
                const quark::STileSprite tileSprite = brush->IsRuleTile()
                    ? quark::tilemaps::ResolveRuleTile(tilemap.m_vRuleTiles[static_cast<size_t>(brush->m_RuleTile)],
                                                       brush->m_RuleTile, tilemap.m_Tiles, { x, y })
                    : brush->m_Sprite;
                const quark::SSprite sprite = GetTileSprite(tilemap, tileSprite);
                if (!sprite.m_IsValid)
                {
                    continue;
                }
                if (sprite.m_Texture.id != texture.id && !vVertices.empty())
                {
                    DrawTexturedTriangles3D(texture, vVertices.data(), static_cast<int>(vVertices.size()));
                    vVertices.clear();
                }
                texture = sprite.m_Texture;
                quark::tilemaps::AppendTile(sprite, { x, y }, tilemap.m_CellSize, tileSprite.m_Transform, color,
                                            previewWorld, vVertices);
            }
        }
        if (!vVertices.empty())
        {
            DrawTexturedTriangles3D(texture, vVertices.data(), static_cast<int>(vVertices.size()));
        }
        EndBlendMode();
    }
    DrawRect(rect, tilemap, world, erasing ? ERASE_COLOR : HOVER_COLOR);
}
