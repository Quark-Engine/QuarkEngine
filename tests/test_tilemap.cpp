#include "test_harness.h"

#include "component.h"
#include "engine/frustum.h"
#include "engine/physics2d_geometry.h"
#include "engine/physics2d_world.h"
#include "engine/sorted_renderer.h"
#include "engine/tile_collider_cache.h"
#include "engine/tilemap_geometry.h"
#include "engine/tilemap_render_cache.h"
#include "engine/tilemap_rules.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using quark::STile;
using quark::STileCoord;
using quark::physics2d::CPhysicsWorld2D;
using quark::physics2d::SPhysicsEvent;
using quark::tilemaps::SCellRect;

namespace
{
    constexpr float STEP = 1.0f / 50.0f;

    int AddEntity(CScene& scene, const Vec3& position)
    {
        const int index = static_cast<int>(scene.m_vEntities.size());
        CEntity entity(index);
        entity.GetTransformComponent()->m_Position = position;
        scene.m_vEntities.push_back(std::move(entity));
        return index;
    }

    CEntity& Entity(CScene& scene, int index)
    {
        return scene.m_vEntities[static_cast<size_t>(index)];
    }

    CTilemapComponent& AddTilemap(CScene& scene, int index)
    {
        auto pTilemap = std::make_shared<CTilemapComponent>();
        pTilemap->m_vTilesets = { "Square" };
        Entity(scene, index).GetComponents()->AddComponent(pTilemap);
        return *pTilemap;
    }

    STile Plain(int sprite, int tileset = 0)
    {
        return { { tileset, sprite }, quark::tilemaps::NO_RULE_TILE };
    }

    STile Rule(int ruleTile)
    {
        return { {}, ruleTile };
    }

    void Simulate(CPhysicsWorld2D& world, CScene& scene, float seconds)
    {
        for (int i = 0; i < static_cast<int>(seconds / STEP); ++i)
        {
            std::vector<SPhysicsEvent> vEvents;
            world.SyncBeforeFixedSteps(scene);
            world.Step(scene, STEP, vEvents);
            world.ApplyInterpolation(scene, 1.0f, 0.0f);
        }
    }
} // anonymous

TEST(tilemap, set_and_erase_tiles)
{
    CTilemapComponent tilemap;
    CHECK(!tilemap.SetTile({ 0, 0 }, Plain(0)));
    tilemap.m_vTilesets = { "a.png", "b.png" };
    CHECK(tilemap.FindTile({ 2, -3 }) == nullptr);
    CHECK(tilemap.SetTile({ 2, -3 }, Plain(4)));
    CHECK(!tilemap.SetTile({ 2, -3 }, Plain(4)));
    CHECK(tilemap.SetTile({ 2, -3 }, Plain(4, 1)));
    CHECK((tilemap.FindTile({ 2, -3 })->m_Sprite == quark::STileSprite{ 1, 4 }));
    CHECK(!tilemap.SetTile({ 2, -3 }, Plain(0, 2)));
    CHECK(!tilemap.SetTile({ 2, -3 }, Rule(0)));
    CHECK(tilemap.EraseTile({ 2, -3 }));
    CHECK(!tilemap.EraseTile({ 2, -3 }));
    CHECK(tilemap.m_Tiles.empty());
    tilemap.SetTile({ 5000000, 0 }, Plain(1));
    CHECK(tilemap.FindTile({ quark::tilemaps::MAX_CELL_COORD, 0 }) != nullptr);
}

TEST(tilemap, cell_from_local_handles_negative_coordinates)
{
    CHECK((quark::tilemaps::CellFromLocal({ 0.5f, 0.5f }, { 1.0f, 1.0f }) == STileCoord{ 0, 0 }));
    CHECK((quark::tilemaps::CellFromLocal({ -0.25f, -1.5f }, { 1.0f, 1.0f }) == STileCoord{ -1, -2 }));
    CHECK((quark::tilemaps::CellFromLocal({ 1.1f, 0.9f }, { 0.5f, 0.5f }) == STileCoord{ 2, 1 }));
    CHECK((quark::tilemaps::CellFromLocal({ 3.0f, 3.0f }, { 0.0f, -1.0f }) == STileCoord{ 300, 300 }));
}

TEST(tilemap, merge_cells_into_rectangles)
{
    quark::TTileCells tiles;
    for (int x = -2; x < 6; ++x)
    {
        tiles[{ x, 0 }] = Plain(0);
        tiles[{ x, 1 }] = Plain(1);
    }
    tiles[{ 10, 0 }] = Plain(0);
    tiles[{ 3, 4 }] = Plain(0);
    tiles[{ 3, 5 }] = Plain(0);
    const std::vector<SCellRect> vRects = quark::tilemaps::MergeCells(tiles);
    CHECK((vRects == std::vector<SCellRect>{ { -2, 0, 6, 2 }, { 10, 0, 11, 1 }, { 3, 4, 4, 6 } }));
    CHECK(quark::tilemaps::MergeCells({}).empty());
    const auto bounds = quark::tilemaps::ComputeBounds(tiles);
    CHECK(bounds.has_value());
    CHECK((*bounds == SCellRect{ -2, 0, 11, 6 }));
}

TEST(tilemap, merged_rectangles_cover_every_cell_once)
{
    quark::TTileCells tiles;
    for (int y = 0; y < 12; ++y)
    {
        for (int x = 0; x < 12; ++x)
        {
            if ((x * 7 + y * 3) % 5 != 0)
            {
                tiles[{ x, y }] = Plain(0);
            }
        }
    }
    int covered = 0;
    for (const SCellRect& rect : quark::tilemaps::MergeCells(tiles))
    {
        for (int y = rect.m_MinY; y < rect.m_MaxY; ++y)
        {
            for (int x = rect.m_MinX; x < rect.m_MaxX; ++x)
            {
                CHECK(tiles.count({ x, y }) == 1);
                ++covered;
            }
        }
    }
    CHECK(covered == static_cast<int>(tiles.size()));
}

TEST(tilemap, line_cells_connect_both_ends)
{
    const std::vector<STileCoord> vCells = quark::tilemaps::LineCells({ 0, 0 }, { 4, -2 });
    CHECK(vCells.size() == 5);
    CHECK((vCells.front() == STileCoord{ 0, 0 }));
    CHECK((vCells.back() == STileCoord{ 4, -2 }));
    CHECK(quark::tilemaps::LineCells({ 3, 3 }, { 3, 3 }).size() == 1);
}

TEST(tilemap, serialization_round_trip)
{
    CTilemapComponent tilemap;
    tilemap.m_vTilesets = { "tiles.png", "props.png" };
    tilemap.m_vRuleTiles.push_back(quark::tilemaps::MakeBlockRuleTile("Ground", 1, 0, 3, false));
    tilemap.m_CellSize = { 0.5f, 2.0f };
    tilemap.m_Color = { 10, 20, 30, 40 };
    tilemap.m_OrderInLayer = 3;
    tilemap.SetTile({ -4, 7 }, Plain(2, 1));
    tilemap.SetTile({ 1, 1 }, Plain(0));
    tilemap.SetTile({ 5, 5 }, Rule(0));
    nlohmann::json json = nlohmann::json::object();
    tilemap.Serialize(json);
    CTilemapComponent loaded;
    loaded.Deserialize(json);
    CHECK(loaded.m_vTilesets == tilemap.m_vTilesets);
    CHECK(loaded.m_vRuleTiles == tilemap.m_vRuleTiles);
    CHECK_NEAR(loaded.m_CellSize.x, 0.5f, 1e-6f);
    CHECK_NEAR(loaded.m_CellSize.y, 2.0f, 1e-6f);
    CHECK(loaded.m_Color.g == 20 && loaded.m_Color.a == 40);
    CHECK(loaded.m_OrderInLayer == 3);
    CHECK(loaded.m_Tiles == tilemap.m_Tiles);
    json["tiles"] = nlohmann::json::array(
        { { 1, 2 }, { 1.5, 2, 3 }, "bad", { 4, 5, 9, 0 }, { 4, 6, -1, 3 }, { 6, 7, 1, 8 }, { 8, 8, -1, 0 } });
    json["cell_size"] = { -1.0f, 0.0f };
    loaded.Deserialize(json);
    CHECK(loaded.m_Tiles.size() == 2);
    CHECK((loaded.FindTile({ 6, 7 })->m_Sprite == quark::STileSprite{ 1, 8 }));
    CHECK(loaded.FindTile({ 8, 8 })->m_RuleTile == 0);
    CHECK(loaded.m_CellSize.x >= quark::tilemaps::MIN_CELL_SIZE);
}

TEST(tilemap, reads_single_tileset_scenes)
{
    CTilemapComponent loaded;
    loaded.Deserialize({ { "tileset", "Square" }, { "tiles", nlohmann::json::array({ { 2, 3, 4 } }) } });
    CHECK((loaded.m_vTilesets == std::vector<std::string>{ "Square" }));
    CHECK((loaded.FindTile({ 2, 3 })->m_Sprite == quark::STileSprite{ 0, 4 }));
}

TEST(tilemap, clone_keeps_tiles)
{
    CTilemapComponent tilemap;
    tilemap.m_vTilesets = { "Square" };
    tilemap.SetTile({ 3, 4 }, Plain(1));
    const std::shared_ptr<IComponent> pClone = CComponentManager::CloneComponent(tilemap);
    CHECK(pClone && pClone->GetType() == COMPONENT_TILEMAP);
    CHECK(static_cast<CTilemapComponent*>(pClone.get())->FindTile({ 3, 4 }) != nullptr);
}

TEST(tilemap, block_rule_tile_picks_edges_and_corners)
{
    CTilemapComponent tilemap;
    tilemap.m_vTilesets = { "terrain.png" };
    CHECK(quark::tilemaps::CanMakeBlockRules(1, 5, 15, false));
    CHECK(!quark::tilemaps::CanMakeBlockRules(3, 5, 15, false));
    CHECK(!quark::tilemaps::CanMakeBlockRules(6, 5, 15, false));
    tilemap.m_vRuleTiles.push_back(quark::tilemaps::MakeBlockRuleTile("Ground", 0, 1, 5, false));
    for (int y = 0; y < 3; ++y)
    {
        for (int x = 0; x < 3; ++x)
        {
            tilemap.SetTile({ x, y }, Rule(0));
        }
    }
    const auto spriteAt = [&tilemap](int x, int y)
    {
        return tilemap.FindTile({ x, y })->m_Sprite.m_Sprite;
    };
    CHECK(spriteAt(0, 2) == 1);
    CHECK(spriteAt(1, 2) == 2);
    CHECK(spriteAt(2, 2) == 3);
    CHECK(spriteAt(0, 1) == 6);
    CHECK(spriteAt(1, 1) == 7);
    CHECK(spriteAt(2, 1) == 8);
    CHECK(spriteAt(0, 0) == 11);
    CHECK(spriteAt(1, 0) == 12);
    CHECK(spriteAt(2, 0) == 13);
    tilemap.EraseTile({ 1, 2 });
    CHECK(spriteAt(1, 1) == 2);
    tilemap.SetTile({ 1, 2 }, Plain(0));
    CHECK(spriteAt(1, 1) == 2);
    tilemap.SetTile({ 7, 7 }, Rule(0));
    CHECK(spriteAt(7, 7) == 2);
}

TEST(tilemap, custom_rules_match_in_order)
{
    CTilemapComponent tilemap;
    tilemap.m_vTilesets = { "a.png", "b.png" };
    quark::SRuleTile ruleTile;
    ruleTile.m_Default = { 0, 9 };
    quark::STileRule alone;
    alone.m_aNeighbors.fill(quark::ETileNeighbor::NOT_SAME);
    alone.m_Sprite = { 1, 1 };
    quark::STileRule anyLeft;
    anyLeft.m_aNeighbors[3] = quark::ETileNeighbor::SAME;
    anyLeft.m_Sprite = { 1, 2 };
    ruleTile.m_vRules = { alone, anyLeft };
    tilemap.m_vRuleTiles.push_back(ruleTile);
    tilemap.SetTile({ 0, 0 }, Rule(0));
    CHECK((tilemap.FindTile({ 0, 0 })->m_Sprite == quark::STileSprite{ 1, 1 }));
    tilemap.SetTile({ 1, 0 }, Rule(0));
    CHECK((tilemap.FindTile({ 0, 0 })->m_Sprite == quark::STileSprite{ 0, 9 }));
    CHECK((tilemap.FindTile({ 1, 0 })->m_Sprite == quark::STileSprite{ 1, 2 }));
    tilemap.m_vRuleTiles[0].m_vRules = { anyLeft, alone };
    tilemap.RefreshRuleTiles();
    CHECK((tilemap.FindTile({ 1, 0 })->m_Sprite == quark::STileSprite{ 1, 2 }));
}

TEST(tilemap, removing_tilesets_and_rule_tiles_shifts_indices)
{
    CTilemapComponent tilemap;
    tilemap.m_vTilesets = { "a.png", "b.png", "c.png" };
    tilemap.m_vRuleTiles.push_back(quark::tilemaps::MakeBlockRuleTile("A", 2, 0, 3, false));
    tilemap.m_vRuleTiles.push_back(quark::tilemaps::MakeBlockRuleTile("B", 1, 0, 3, false));
    tilemap.SetTile({ 0, 0 }, Plain(1, 0));
    tilemap.SetTile({ 1, 0 }, Plain(2, 1));
    tilemap.SetTile({ 2, 0 }, Plain(3, 2));
    tilemap.SetTile({ 0, 5 }, Rule(0));
    tilemap.SetTile({ 5, 5 }, Rule(1));
    tilemap.RemoveTileset(1);
    CHECK((tilemap.m_vTilesets == std::vector<std::string>{ "a.png", "c.png" }));
    CHECK(tilemap.FindTile({ 1, 0 }) == nullptr);
    CHECK((tilemap.FindTile({ 2, 0 })->m_Sprite == quark::STileSprite{ 1, 3 }));
    CHECK(tilemap.m_vRuleTiles[0].m_Default.m_Tileset == 1);
    CHECK(tilemap.m_vRuleTiles[1].m_Default.m_Tileset == -1);
    tilemap.RemoveRuleTile(0);
    CHECK(tilemap.m_vRuleTiles.size() == 1);
    CHECK(tilemap.FindTile({ 0, 5 }) == nullptr);
    CHECK(tilemap.FindTile({ 5, 5 })->m_RuleTile == 0);
}

TEST(tilemap, flood_fill_stays_inside_region)
{
    quark::TTileCells tiles;
    for (int x = 0; x < 6; ++x)
    {
        tiles[{ x, 0 }] = Plain(0);
        tiles[{ x, 4 }] = Plain(0);
    }
    for (int y = 1; y < 4; ++y)
    {
        tiles[{ 0, y }] = Plain(0);
        tiles[{ 5, y }] = Plain(0);
    }
    tiles[{ 2, 2 }] = Plain(1);
    const quark::tilemaps::SCellRect bounds = { 0, 0, 6, 5 };
    const auto vEmpty = quark::tilemaps::FloodFillCells(tiles, { 1, 1 }, bounds, 1000);
    CHECK(vEmpty.size() == 11);
    CHECK(std::find(vEmpty.begin(), vEmpty.end(), STileCoord{ 2, 2 }) == vEmpty.end());
    CHECK(quark::tilemaps::FloodFillCells(tiles, { 0, 0 }, bounds, 1000).size() == 18);
    CHECK(quark::tilemaps::FloodFillCells(tiles, { 2, 2 }, bounds, 1000).size() == 1);
    CHECK(quark::tilemaps::FloodFillCells(tiles, { 1, 1 }, bounds, 5).empty());
    CHECK(quark::tilemaps::FloodFillCells(tiles, { 9, 9 }, bounds, 1000).empty());
}

TEST(tilemap, rule_tile_json_round_trip)
{
    quark::SRuleTile ruleTile = quark::tilemaps::MakeBlockRuleTile("Ground", 2, 4, 8, false);
    ruleTile.m_vRules[0].m_aNeighbors[0] = quark::ETileNeighbor::SAME;
    CHECK(quark::tilemaps::RuleTileFromJson(quark::tilemaps::ToJson(ruleTile)) == ruleTile);
    nlohmann::json json = quark::tilemaps::ToJson(ruleTile);
    json["rules"][0]["neighbors"][1] = 7;
    CHECK(quark::tilemaps::RuleTileFromJson(json).m_vRules[0].m_aNeighbors[1] == quark::ETileNeighbor::DONT_CARE);
}

TEST(tilemap, collider_holds_dynamic_body)
{
    CScene scene;
    CPhysicsWorld2D world;
    world.SetGravity({ 0.0f, -10.0f });
    const int ground = AddEntity(scene, { -5.0f, -1.0f, 0.0f });
    CTilemapComponent& tilemap = AddTilemap(scene, ground);
    for (int x = 0; x < 10; ++x)
    {
        tilemap.SetTile({ x, 0 }, Plain(0));
    }
    Entity(scene, ground).GetComponents()->AddComponent(std::make_shared<CTilemapCollider2DComponent>());
    const int box = AddEntity(scene, { 0.3f, 3.0f, 0.0f });
    auto pBox = std::make_shared<CBoxCollider2DComponent>();
    Entity(scene, box).GetComponents()->AddComponent(pBox);
    Entity(scene, box).GetComponents()->AddComponent(std::make_shared<CRigidbody2DComponent>());
    Simulate(world, scene, 3.0f);
    const Vec3& position = Entity(scene, box).GetTransformComponent()->m_Position;
    CHECK_NEAR(position.y, 0.5f, 0.05f);
    CHECK_NEAR(position.x, 0.3f, 0.05f);
    CHECK(Entity(scene, box).Get<CRigidbody2DComponent>()->m_IsGrounded ||
          Entity(scene, box).Get<CRigidbody2DComponent>()->m_IsSleeping);
}

TEST(tilemap, sleeping_body_falls_when_tiles_below_are_erased)
{
    CScene scene;
    CPhysicsWorld2D world;
    const int ground = AddEntity(scene, { 0.0f, 0.0f, 0.0f });
    CTilemapComponent& tilemap = AddTilemap(scene, ground);
    for (int x = 0; x < 100; ++x)
    {
        tilemap.SetTile({ x, x % 2 }, Plain(0));
    }
    Entity(scene, ground).GetComponents()->AddComponent(std::make_shared<CTilemapCollider2DComponent>());
    const int box = AddEntity(scene, { 50.5f, 1.6f, 0.0f });
    Entity(scene, box).GetComponents()->AddComponent(std::make_shared<CCircleCollider2DComponent>());
    Entity(scene, box).GetComponents()->AddComponent(std::make_shared<CRigidbody2DComponent>());
    const CRigidbody2DComponent& body = *Entity(scene, box).Get<CRigidbody2DComponent>();
    for (int step = 0; step < 500 && !body.m_IsSleeping; ++step)
    {
        Simulate(world, scene, 0.02f);
    }
    CHECK(body.m_IsSleeping);
    const float restHeight = Entity(scene, box).GetTransformComponent()->m_Position.y;
    for (int x = 45; x < 56; ++x)
    {
        tilemap.EraseTile({ x, x % 2 });
    }
    Simulate(world, scene, 0.5f);
    CHECK(Entity(scene, box).GetTransformComponent()->m_Position.y < restHeight - 0.5f);
}

TEST(tilemap, collider_cache_reuses_and_finds_pieces)
{
    using namespace quark::physics2d;
    CTilemapComponent tilemap;
    tilemap.m_vTilesets = { "Square" };
    for (int x = 0; x < 400; x += 2)
    {
        tilemap.SetTile({ x, x % 7 }, Plain(0));
    }
    CTileColliderCache cache;
    const Mat4 world = Mat4Identity();
    const CTileColliderCache::SEntry& entry = cache.GetEntry(1, tilemap, { 0.0f, 0.0f }, world);
    CHECK(entry.m_vPieces.size() == 200);
    CHECK(!cache.HasChanged(entry));
    CHECK(entry.FindPieces({}).empty());
    const SBounds region = { { 99.5f, -1.0f }, { 104.5f, 10.0f } };
    CHECK(entry.FindPieces({ region }).size() == 3);
    CHECK(entry.FindPieces({ region, region }).size() == 3);
    const STilePiece* pPieces = entry.m_vPieces.data();
    CHECK(cache.GetEntry(1, tilemap, { 0.0f, 0.0f }, world).m_vPieces.data() == pPieces);
    tilemap.EraseTile({ 100, 100 % 7 });
    CHECK(cache.HasChanged(cache.GetEntry(1, tilemap, { 0.0f, 0.0f }, world)));
    CHECK(entry.FindPieces({ region }).size() == 2);
    cache.EndStep();
    CHECK(!cache.HasChanged(entry));
    CHECK(cache.GetEntry(1, tilemap, { 5.0f, 0.0f }, world).FindPieces({ region }).size() == 3);
    for (int step = 0; step < 200; ++step)
    {
        cache.EndStep();
    }
    CHECK(cache.GetSize() == 0);
}

TEST(tilemap, chunks_outside_the_view_are_culled)
{
    using quark::CTilemapRenderCache;
    Camera3D camera = {};
    camera.position = { 8.0f, 8.0f, 10.0f };
    camera.target = { 8.0f, 8.0f, 0.0f };
    camera.up = { 0.0f, 1.0f, 0.0f };
    camera.fovy = 10.0f;
    camera.projection = CAMERA_ORTHOGRAPHIC;
    const quark::SFrustum frustum = quark::BuildCameraFrustum(camera, 1.0f);
    const Vec2 cellSize = { 1.0f, 1.0f };
    const Mat4 identity = Mat4Identity();
    CHECK(CTilemapRenderCache::IsChunkVisible({ 0, 0 }, cellSize, identity, frustum));
    CHECK(!CTilemapRenderCache::IsChunkVisible({ 1, 0 }, cellSize, identity, frustum));
    CHECK(!CTilemapRenderCache::IsChunkVisible({ 0, -1 }, cellSize, identity, frustum));
    CHECK(CTilemapRenderCache::IsChunkVisible({ 1, 0 }, { 0.5f, 0.5f }, identity, frustum));
    CHECK(CTilemapRenderCache::IsChunkVisible({ 1, 0 }, cellSize, MatrixTranslate(-16.0f, 0.0f, 0.0f), frustum));
    CHECK(!CTilemapRenderCache::IsChunkVisible({ 0, 0 }, cellSize, MatrixTranslate(-16.0f, 0.0f, 0.0f), frustum));
    CHECK(CTilemapRenderCache::IsChunkVisible({ 9, 9 }, cellSize, identity, quark::SFrustum{}));
}

TEST(tilemap, collider_follows_offset_and_disable)
{
    CScene scene;
    CPhysicsWorld2D world;
    const int ground = AddEntity(scene, { 0.0f, 0.0f, 0.0f });
    CTilemapComponent& tilemap = AddTilemap(scene, ground);
    tilemap.SetTile({ 0, 0 }, Plain(0));
    auto pCollider = std::make_shared<CTilemapCollider2DComponent>();
    pCollider->m_Offset = { 0.0f, 2.0f };
    Entity(scene, ground).GetComponents()->AddComponent(pCollider);
    const auto point = quark::physics2d::MakeCircle({ 0.5f, 5.0f }, 0.0f);
    const auto vHits = world.Query(scene, point, { 0.0f, -10.0f }, {});
    CHECK(vHits.size() == 1);
    CHECK(!vHits.empty() && vHits[0].m_EntityId == Entity(scene, ground).m_Id);
    CHECK(!vHits.empty() && std::fabs(vHits[0].m_Point.y - 3.0f) < 0.01f);
    pCollider->m_Enabled = false;
    CHECK(world.Query(scene, point, { 0.0f, -10.0f }, {}).empty());
}

TEST(tilemap, sorted_renderer_collects_tilemaps)
{
    CScene scene;
    const int index = AddEntity(scene, { 0.0f, 0.0f, 0.0f });
    CTilemapComponent& tilemap = AddTilemap(scene, index);
    Camera3D camera = {};
    camera.position = { 0.0f, 0.0f, 10.0f };
    camera.up = { 0.0f, 1.0f, 0.0f };
    camera.fovy = 10.0f;
    camera.projection = CAMERA_ORTHOGRAPHIC;
    CHECK(quark::CSortedRenderer::Collect(scene, camera, 0xFFFFFFFFu).empty());
    tilemap.SetTile({ 0, 0 }, Plain(0));
    const auto vItems = quark::CSortedRenderer::Collect(scene, camera, 0xFFFFFFFFu);
    CHECK(vItems.size() == 1);
    CHECK(!vItems.empty() && vItems[0].m_pTilemap == &tilemap);
}

TEST(tilemap, chunk_of_floors_negative_cells)
{
    using quark::tilemaps::ChunkOf;
    CHECK((ChunkOf({ 0, 0 }) == STileCoord{ 0, 0 }));
    CHECK((ChunkOf({ 15, 16 }) == STileCoord{ 0, 1 }));
    CHECK((ChunkOf({ -1, -16 }) == STileCoord{ -1, -1 }));
    CHECK((ChunkOf({ -17, 31 }) == STileCoord{ -2, 1 }));
}

TEST(tilemap, edits_mark_only_touched_chunks)
{
    CTilemapComponent tilemap;
    tilemap.m_vTilesets = { "a.png" };
    const std::uint64_t layoutRevision = tilemap.GetLayoutRevision();
    CHECK(tilemap.SetTile({ 5, 5 }, Plain(0)));
    CHECK(tilemap.GetLayoutRevision() == layoutRevision);
    CHECK(tilemap.GetChunkRevisions().size() == 1);
    CHECK(tilemap.GetChunkRevisions().count({ 0, 0 }) == 1);
    const std::uint64_t revision = tilemap.GetRevision();
    CHECK(!tilemap.SetTile({ 5, 5 }, Plain(0)));
    CHECK(tilemap.GetRevision() == revision);
    CHECK(tilemap.SetTile({ 16, 0 }, Plain(1)));
    CHECK(tilemap.GetRevision() > revision);
    CHECK(tilemap.GetChunkRevisions().count({ 1, 0 }) == 1);
    CHECK(tilemap.GetChunkRevisions().count({ 0, -1 }) == 1);
    CHECK(tilemap.GetChunkRevisions().at({ 0, 0 }) == tilemap.GetRevision());
    tilemap.ClearTiles();
    CHECK(tilemap.m_Tiles.empty());
    CHECK(tilemap.GetLayoutRevision() != layoutRevision);
    CHECK(tilemap.GetChunkRevisions().empty());
}

TEST(tilemap, copies_and_loads_get_distinct_revisions)
{
    CTilemapComponent tilemap;
    tilemap.m_vTilesets = { "a.png" };
    tilemap.SetTile({ 0, 0 }, Plain(0));
    CTilemapComponent copy = tilemap;
    CHECK(copy.GetRevision() == tilemap.GetRevision());
    copy.SetTile({ 1, 0 }, Plain(0));
    tilemap.SetTile({ 2, 0 }, Plain(0));
    CHECK(copy.GetRevision() != tilemap.GetRevision());
    nlohmann::json json;
    tilemap.Serialize(json);
    CTilemapComponent loaded;
    loaded.Deserialize(json);
    CHECK(loaded.GetLayoutRevision() != tilemap.GetLayoutRevision());
    CHECK(loaded.m_Tiles == tilemap.m_Tiles);
}

TEST(tilemap, inner_corner_template_resolves_diagonal_holes)
{
    CTilemapComponent tilemap;
    tilemap.m_vTilesets = { "a.png" };
    CHECK(quark::tilemaps::CanMakeBlockRules(0, 5, 15, true));
    CHECK(!quark::tilemaps::CanMakeBlockRules(1, 5, 15, true));
    CHECK(!quark::tilemaps::CanMakeBlockRules(0, 4, 12, true));
    tilemap.m_vRuleTiles.push_back(quark::tilemaps::MakeBlockRuleTile("Ground", 0, 0, 5, true));
    CHECK(tilemap.m_vRuleTiles[0].m_vRules.size() == 13);
    for (int y = 0; y < 5; ++y)
    {
        for (int x = 0; x < 5; ++x)
        {
            tilemap.SetTile({ x, y }, Rule(0));
        }
    }
    CHECK(tilemap.FindTile({ 2, 2 })->m_Sprite.m_Sprite == 6);
    tilemap.EraseTile({ 3, 1 });
    CHECK(tilemap.FindTile({ 2, 2 })->m_Sprite.m_Sprite == 3);
    tilemap.SetTile({ 3, 1 }, Rule(0));
    tilemap.EraseTile({ 1, 3 });
    CHECK(tilemap.FindTile({ 2, 2 })->m_Sprite.m_Sprite == 9);
    CHECK(tilemap.FindTile({ 0, 0 })->m_Sprite.m_Sprite == 10);
}

TEST(tilemap, transforms_rotate_flip_and_round_trip)
{
    using namespace quark::tilemaps;
    CHECK(GetRotation(RotateTransform(0, 1)) == 1);
    CHECK(GetRotation(RotateTransform(0, -1)) == 3);
    CHECK(RotateTransform(RotateTransform(TRANSFORM_FLIP_X, 2), 2) == TRANSFORM_FLIP_X);
    CHECK(FlipTransform(0, true) == TRANSFORM_FLIP_X);
    CHECK(FlipTransform(RotateTransform(0, 1), true) == (RotateTransform(0, 1) | TRANSFORM_FLIP_Y));
    CTilemapComponent tilemap;
    tilemap.m_vTilesets = { "a.png" };
    STile tile = Plain(2);
    tile.m_Sprite.m_Transform = RotateTransform(TRANSFORM_FLIP_Y, 3);
    CHECK(tilemap.SetTile({ 1, 1 }, tile));
    CHECK(tilemap.SetTile({ 1, 1 }, Plain(2)));
    CHECK(tilemap.SetTile({ 1, 1 }, tile));
    STile invalid = Plain(2);
    invalid.m_Sprite.m_Transform = 64;
    CHECK(!tilemap.SetTile({ 2, 1 }, invalid));
    quark::SRuleTile ruleTile = MakeBlockRuleTile("Ground", 0, 0, 3, false);
    ruleTile.m_vRules[0].m_Sprite.m_Transform = TRANSFORM_FLIP_X;
    tilemap.m_vRuleTiles.push_back(ruleTile);
    nlohmann::json json;
    tilemap.Serialize(json);
    CTilemapComponent loaded;
    loaded.Deserialize(json);
    CHECK(loaded.FindTile({ 1, 1 }) && loaded.FindTile({ 1, 1 })->m_Sprite.m_Transform == tile.m_Sprite.m_Transform);
    CHECK(loaded.m_vRuleTiles[0].m_vRules[0].m_Sprite.m_Transform == TRANSFORM_FLIP_X);
}

TEST(tilemap, animations_cycle_frames_and_serialize)
{
    using namespace quark::tilemaps;
    quark::STileAnimation animation;
    animation.m_First = { 0, 4 };
    animation.m_FrameCount = 3;
    animation.m_FramesPerSecond = 2.0f;
    const quark::STileSprite placed = { 0, 4, TRANSFORM_FLIP_X };
    CHECK(AnimationFrame(animation, placed, 0.0).m_Sprite == 4);
    CHECK(AnimationFrame(animation, placed, 0.6).m_Sprite == 5);
    CHECK(AnimationFrame(animation, placed, 1.2).m_Sprite == 6);
    CHECK(AnimationFrame(animation, placed, 1.6).m_Sprite == 4);
    CHECK(AnimationFrame(animation, placed, 0.6).m_Transform == TRANSFORM_FLIP_X);
    CHECK(FindAnimation({ animation }, placed) == 0);
    CHECK(FindAnimation({ animation }, { 0, 5 }) == -1);
    quark::STileAnimation broken;
    broken.m_FrameCount = -4;
    broken.m_FramesPerSecond = 1e9f;
    CHECK(ClampAnimation(broken).m_FrameCount == 1);
    CHECK(ClampAnimation(broken).m_FramesPerSecond == MAX_ANIMATION_FPS);
    CTilemapComponent tilemap;
    tilemap.m_vTilesets = { "a.png", "b.png" };
    tilemap.m_vAnimations = { animation, { { 1, 0 }, 2, 6.0f } };
    nlohmann::json json;
    tilemap.Serialize(json);
    CTilemapComponent loaded;
    loaded.Deserialize(json);
    CHECK(loaded.m_vAnimations == tilemap.m_vAnimations);
    loaded.RemoveTileset(0);
    CHECK(loaded.m_vAnimations.size() == 1);
    CHECK(loaded.m_vAnimations[0].m_First.m_Tileset == 0);
}

TEST(tilemap, animations_play_custom_frame_lists)
{
    using namespace quark::tilemaps;
    quark::STileAnimation animation;
    animation.m_First = { 0, 2 };
    animation.m_FramesPerSecond = 1.0f;
    animation.m_vFrames = { 2, 7, -1, 0 };
    animation = ClampAnimation(animation);
    CHECK(animation.m_vFrames == std::vector<int>({ 2, 7, 0 }));
    CHECK(GetAnimationLength(animation) == 3);
    CHECK(AnimationFrame(animation, { 0, 2 }, 0.5).m_Sprite == 2);
    CHECK(AnimationFrame(animation, { 0, 2 }, 1.5).m_Sprite == 7);
    CHECK(AnimationFrame(animation, { 0, 2 }, 2.5).m_Sprite == 0);
    CHECK(AnimationFrame(animation, { 0, 2 }, 3.5).m_Sprite == 2);
    CHECK(AnimationFromJson(ToJson(animation)) == animation);
    quark::STileAnimation consecutive;
    consecutive.m_First = { 0, 1 };
    CHECK(!ToJson(consecutive).contains("sequence"));
    nlohmann::json json = ToJson(consecutive);
    json["sequence"] = nlohmann::json::array();
    for (int i = 0; i < MAX_ANIMATION_FRAMES + 10; ++i)
    {
        json["sequence"].push_back(i);
    }
    CHECK(GetAnimationLength(AnimationFromJson(json)) == MAX_ANIMATION_FRAMES);
}
