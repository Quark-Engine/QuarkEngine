#include "scripting/script_callbacks.h"

#include "component.h"
#include "engine/sprite_system.h"
#include "engine/tilemap_rules.h"
#include "engine/transform.h"
#include "entity.h"
#include "QuarkEngine/SDK.h"
#include "scene.h"
#include "scripting/script_callback_utils.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>

namespace quark::script
{
    void RegisterSpriteCallbacks()
    {
        g_SceneCallbacks.pfnSpriteSetImage = [](CScriptEntity* pEntity, const char* pSprite, int spriteIndex)
        {
            CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            if (pRenderer && pSprite)
            {
                pRenderer->m_Sprite = pSprite;
                pRenderer->m_SpriteIndex = std::max(0, spriteIndex);
            }
        };

        g_SceneCallbacks.pfnSpriteGetImage = [](CScriptEntity* pEntity) -> const char*
        {
            const CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            return pRenderer ? pRenderer->m_Sprite.c_str() : "";
        };

        g_SceneCallbacks.pfnSpriteSetProperty = [](CScriptEntity* pEntity, int property, int value)
        {
            CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            if (!pRenderer)
            {
                return;
            }
            switch (static_cast<ESpriteProperty>(property))
            {
                case ESpriteProperty::SPRITE_INDEX:
                    pRenderer->m_SpriteIndex = std::max(0, value);
                    break;
                case ESpriteProperty::FLIP_X:
                    pRenderer->m_FlipX = value != 0;
                    break;
                case ESpriteProperty::FLIP_Y:
                    pRenderer->m_FlipY = value != 0;
                    break;
                case ESpriteProperty::ORDER_IN_LAYER:
                    pRenderer->m_OrderInLayer = value;
                    break;
                case ESpriteProperty::RECEIVES_LIGHT:
                    pRenderer->m_IsLit = value != 0;
                    break;
                case ESpriteProperty::SPRITE_COUNT:
                    break;
            }
        };

        g_SceneCallbacks.pfnSpriteGetProperty = [](CScriptEntity* pEntity, int property) -> int
        {
            const CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            if (!pRenderer)
            {
                return 0;
            }
            switch (static_cast<ESpriteProperty>(property))
            {
                case ESpriteProperty::SPRITE_INDEX:
                    return pRenderer->m_SpriteIndex;
                case ESpriteProperty::SPRITE_COUNT:
                    return quark::CSpriteSystem::Get().GetSpriteCount(pRenderer->m_Sprite);
                case ESpriteProperty::FLIP_X:
                    return pRenderer->m_FlipX ? 1 : 0;
                case ESpriteProperty::FLIP_Y:
                    return pRenderer->m_FlipY ? 1 : 0;
                case ESpriteProperty::ORDER_IN_LAYER:
                    return pRenderer->m_OrderInLayer;
                case ESpriteProperty::RECEIVES_LIGHT:
                    return pRenderer->m_IsLit ? 1 : 0;
            }
            return 0;
        };

        g_SceneCallbacks.pfnSpriteSetColor = [](CScriptEntity* pEntity, Color color)
        {
            if (CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity))
            {
                pRenderer->m_Color = color;
            }
        };

        g_SceneCallbacks.pfnSpriteGetColor = [](CScriptEntity* pEntity) -> Color
        {
            const CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            return pRenderer ? pRenderer->m_Color : WHITE;
        };

        g_SceneCallbacks.pfnSpriteSetSortingLayer = [](CScriptEntity* pEntity, const char* pLayer)
        {
            CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            const quark::SSortingLayerSettings& layers = quark::CSortingLayers::Get().GetSettings();
            const int layer = pLayer ? layers.FindLayer(pLayer) : -1;
            if (pRenderer && layer >= 0)
            {
                pRenderer->m_SortingLayerId = layers.m_vLayers[static_cast<size_t>(layer)].m_Id;
            }
        };

        g_SceneCallbacks.pfnTilemapSetTile = [](CScriptEntity* pEntity, Vec2i cell, int tileset, int sprite)
        {
            CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            quark::STile tile;
            if (tileset < 0)
            {
                tile.m_RuleTile = sprite;
            }
            else
            {
                tile.m_Sprite = { tileset, sprite };
            }
            return pTilemap && pTilemap->SetTile({ cell.x, cell.y }, tile);
        };

        g_SceneCallbacks.pfnTilemapClearTile = [](CScriptEntity* pEntity, Vec2i cell)
        {
            CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            return pTilemap && pTilemap->EraseTile({ cell.x, cell.y });
        };

        g_SceneCallbacks.pfnTilemapGetTile = [](CScriptEntity* pEntity, Vec2i cell, int property) -> int
        {
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            const quark::STile* pTile = pTilemap ? pTilemap->FindTile({ cell.x, cell.y }) : nullptr;
            if (!pTile)
            {
                return -1;
            }
            switch (static_cast<ETilemapTileProperty>(property))
            {
                case ETilemapTileProperty::SPRITE:
                    return pTile->m_Sprite.m_Sprite;
                case ETilemapTileProperty::TILESET:
                    return pTile->m_Sprite.m_Tileset;
                case ETilemapTileProperty::RULE_TILE:
                    return pTile->m_RuleTile;
                case ETilemapTileProperty::TRANSFORM:
                    return pTile->m_Sprite.m_Transform;
            }
            return -1;
        };

        g_SceneCallbacks.pfnTilemapFindRuleTile = [](CScriptEntity* pEntity, const char* pName) -> int
        {
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            if (!pTilemap || !pName)
            {
                return -1;
            }
            const auto it = std::find_if(pTilemap->m_vRuleTiles.begin(), pTilemap->m_vRuleTiles.end(),
                                         [pName](const quark::SRuleTile& ruleTile)
                                         {
                                             return ruleTile.m_Name == pName;
                                         });
            return it != pTilemap->m_vRuleTiles.end() ? static_cast<int>(it - pTilemap->m_vRuleTiles.begin()) : -1;
        };

        g_SceneCallbacks.pfnTilemapWorldToCell = [](CScriptEntity* pEntity, Vec3 position) -> Vec2i
        {
            const CScene* pScene = CScriptEngine::Get().GetActiveScene();
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            if (!pScene || !pTilemap)
            {
                return { 0, 0 };
            }
            const Mat4 inverse = MatrixInvert(quark::ComposeWorld(*pScene, *pEntity->GetRawEntity()));
            const Vec3 local = Vec3(inverse * position);
            const quark::STileCoord cell = quark::tilemaps::CellFromLocal({ local.x, local.y }, pTilemap->m_CellSize);
            return { cell.m_X, cell.m_Y };
        };

        g_SceneCallbacks.pfnTilemapCellToWorld = [](CScriptEntity* pEntity, Vec2i cell) -> Vec3
        {
            const CScene* pScene = CScriptEngine::Get().GetActiveScene();
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            if (!pScene || !pTilemap)
            {
                return { 0.0f, 0.0f, 0.0f };
            }
            const Vec2 size = quark::tilemaps::ClampCellSize(pTilemap->m_CellSize);
            const Vec2 center = quark::tilemaps::CellMin({ cell.x, cell.y }, size) + size * 0.5f;
            return Vec3(quark::ComposeWorld(*pScene, *pEntity->GetRawEntity()) * Vec3{ center.x, center.y, 0.0f });
        };

        g_SceneCallbacks.pfnTilemapSetReceivingLight = [](CScriptEntity* pEntity, bool value)
        {
            if (CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity))
            {
                pTilemap->m_IsLit = value;
            }
        };

        g_SceneCallbacks.pfnTilemapIsReceivingLight = [](CScriptEntity* pEntity)
        {
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            return pTilemap && pTilemap->m_IsLit;
        };

        g_SceneCallbacks.pfnTilemapClearAll = [](CScriptEntity* pEntity)
        {
            if (CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity))
            {
                pTilemap->ClearTiles();
            }
        };

        g_SceneCallbacks.pfnTilemapGetTileCount = [](CScriptEntity* pEntity) -> int
        {
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            return pTilemap ? static_cast<int>(pTilemap->m_Tiles.size()) : 0;
        };

        g_SceneCallbacks.pfnTilemapGetBounds = [](CScriptEntity* pEntity, Vec2i* pOutMin, Vec2i* pOutSize)
        {
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            const std::optional<quark::tilemaps::SCellRect> bounds =
                pTilemap ? quark::tilemaps::ComputeBounds(pTilemap->m_Tiles) : std::nullopt;
            if (!bounds || !pOutMin || !pOutSize)
            {
                return false;
            }
            *pOutMin = { bounds->m_MinX, bounds->m_MinY };
            *pOutSize = { bounds->m_MaxX - bounds->m_MinX, bounds->m_MaxY - bounds->m_MinY };
            return true;
        };

        g_SceneCallbacks.pfnTilemapSetTransformedTile =
            [](CScriptEntity* pEntity, Vec2i cell, int tileset, int sprite, int transform)
        {
            CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            quark::STile tile;
            tile.m_Sprite = { tileset, sprite, transform };
            return pTilemap && pTilemap->SetTile({ cell.x, cell.y }, tile);
        };

        g_SceneCallbacks.pfnTilemapSetAnimation =
            [](CScriptEntity* pEntity, int tileset, int sprite, const int* pFrames, int frameCount, float fps)
        {
            CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            if (!pTilemap || tileset < 0 || tileset >= static_cast<int>(pTilemap->m_vTilesets.size()) || sprite < 0 ||
                sprite > quark::tilemaps::MAX_TILE_INDEX || frameCount <= 0)
            {
                return false;
            }
            quark::STileAnimation animation;
            animation.m_First = { tileset, sprite };
            animation.m_FrameCount = frameCount;
            animation.m_FramesPerSecond = fps;
            if (pFrames)
            {
                const int count = std::min(frameCount, quark::tilemaps::MAX_ANIMATION_FRAMES);
                animation.m_vFrames.assign(pFrames, pFrames + count);
            }
            animation = quark::tilemaps::ClampAnimation(animation);
            if (pFrames && animation.m_vFrames.empty())
            {
                return false;
            }
            const int existing = quark::tilemaps::FindAnimation(pTilemap->m_vAnimations, animation.m_First);
            if (existing < 0)
            {
                pTilemap->m_vAnimations.push_back(std::move(animation));
                return true;
            }
            quark::STileAnimation& current = pTilemap->m_vAnimations[static_cast<size_t>(existing)];
            if (current == animation)
            {
                return false;
            }
            current = std::move(animation);
            return true;
        };

        g_SceneCallbacks.pfnTilemapClearAnimation = [](CScriptEntity* pEntity, int tileset, int sprite)
        {
            CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            const int existing =
                pTilemap ? quark::tilemaps::FindAnimation(pTilemap->m_vAnimations, { tileset, sprite }) : -1;
            if (existing < 0)
            {
                return false;
            }
            pTilemap->m_vAnimations.erase(pTilemap->m_vAnimations.begin() + existing);
            return true;
        };

        g_SceneCallbacks.pfnTilemapGetAnimationCount = [](CScriptEntity* pEntity) -> int
        {
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            return pTilemap ? static_cast<int>(pTilemap->m_vAnimations.size()) : 0;
        };

        g_SceneCallbacks.pfnSpriteGetSortingLayer = [](CScriptEntity* pEntity) -> const char*
        {
            const CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            const std::string* pName =
                pRenderer ? quark::CSortingLayers::Get().FindName(pRenderer->m_SortingLayerId) : nullptr;
            return pName ? pName->c_str() : "";
        };
    }
} // quark::script
