#include "engine/sorted_renderer.h"

#include "component.h"
#include "engine/particle_emitter.h"
#include "engine/particle_system.h"
#include "engine/sorting_layers.h"
#include "engine/sprite_geometry.h"
#include "engine/sprite_system.h"
#include "engine/transform.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <tuple>

namespace quark
{
    namespace
    {
        constexpr float DEPTH_STEPS_PER_UNIT = 1000.0f;

        bool IsLayerVisible(std::uint32_t visibleLayers, const CEntity& entity)
        {
            return entity.m_Layer < 0 || entity.m_Layer >= 32 || (visibleLayers >> entity.m_Layer & 1u) != 0;
        }

        bool HasVisibleParticles(const CParticleSystemComponent& particles)
        {
            return particles.m_Enabled && particles.m_Settings.m_Renderer.m_Enabled && particles.GetEmitter() &&
                !particles.GetEmitter()->GetParticles().empty();
        }
    } // anonymous

    CSortedRenderer& CSortedRenderer::Get()
    {
        static CSortedRenderer s_Instance;
        return s_Instance;
    }

    std::vector<SSortedItem> CSortedRenderer::Collect(const CScene& scene, const Camera3D& camera,
                                                      std::uint32_t visibleLayers)
    {
        std::vector<SSortedItem> vItems;
        const Vec3 forward = (camera.target - camera.position).normalized();
        for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
        {
            const CEntity& entity = scene.m_vEntities[static_cast<size_t>(i)];
            const CSpriteRendererComponent* pSprite = entity.Get<CSpriteRendererComponent>();
            const CParticleSystemComponent* pParticles = entity.Get<CParticleSystemComponent>();
            const bool drawSprite = pSprite && pSprite->m_Enabled && !pSprite->m_Sprite.empty();
            const bool drawParticles = pParticles && HasVisibleParticles(*pParticles);
            const CTilemapComponent* pTilemap = entity.Get<CTilemapComponent>();
            const bool drawTilemap = pTilemap && pTilemap->m_Enabled && !pTilemap->m_Tiles.empty();
            if ((!drawSprite && !drawParticles && !drawTilemap) || !IsLayerVisible(visibleLayers, entity))
            {
                continue;
            }
            SSortedItem item;
            item.m_EntityIndex = i;
            item.m_World = ComposeWorld(scene, i);
            const Vec3 origin = { item.m_World.m[12], item.m_World.m[13], item.m_World.m[14] };
            item.m_Depth = std::llround((origin - camera.position).dot(forward) * DEPTH_STEPS_PER_UNIT);
            const auto add = [&vItems, &item](int layerId, int order)
            {
                item.m_LayerRank = CSortingLayers::Get().GetRank(layerId);
                item.m_OrderInLayer = order;
                vItems.push_back(item);
            };
            if (drawSprite)
            {
                item.m_pSprite = pSprite;
                add(pSprite->m_SortingLayerId, pSprite->m_OrderInLayer);
                item.m_pSprite = nullptr;
            }
            if (drawTilemap)
            {
                item.m_pTilemap = pTilemap;
                add(pTilemap->m_SortingLayerId, pTilemap->m_OrderInLayer);
                item.m_pTilemap = nullptr;
            }
            if (drawParticles)
            {
                item.m_pParticles = pParticles;
                add(pParticles->m_Settings.m_Renderer.m_SortingLayerId,
                    pParticles->m_Settings.m_Renderer.m_OrderInLayer);
            }
        }
        std::stable_sort(vItems.begin(), vItems.end(),
                         [](const SSortedItem& left, const SSortedItem& right)
                         {
                             return std::tuple(left.m_LayerRank, left.m_OrderInLayer, -left.m_Depth) <
                                 std::tuple(right.m_LayerRank, right.m_OrderInLayer, -right.m_Depth);
                         });
        return vItems;
    }

    void CSortedRenderer::Render(const CScene& scene, const Camera3D& camera, std::uint32_t visibleLayers)
    {
        CSpriteSystem::Get().ApplyPendingReload();
        Texture2D batchTexture = {};
        for (const SSortedItem& item : Collect(scene, camera, visibleLayers))
        {
            if (item.m_pParticles)
            {
                FlushSprites(batchTexture);
                CParticleSystem::Get().Render(*item.m_pParticles, item.m_World, camera);
                continue;
            }
            if (item.m_pTilemap)
            {
                AppendTilemap(*item.m_pTilemap, item.m_World, batchTexture);
                continue;
            }
            const SSprite sprite = CSpriteSystem::Get().GetSprite(*item.m_pSprite);
            if (!sprite.m_IsValid)
            {
                continue;
            }
            if (sprite.m_Texture.id != batchTexture.id)
            {
                FlushSprites(batchTexture);
                batchTexture = sprite.m_Texture;
            }
            sprites::AppendQuad(sprite, item.m_pSprite->m_FlipX, item.m_pSprite->m_FlipY, item.m_pSprite->m_Color,
                                item.m_World, m_vVertices);
        }
        FlushSprites(batchTexture);
    }

    void CSortedRenderer::AppendTilemap(const CTilemapComponent& tilemap, const Mat4& world, Texture2D& batchTexture)
    {
        const int tilesetCount = static_cast<int>(tilemap.m_vTilesets.size());
        for (int tileset = 0; tileset < tilesetCount; ++tileset)
        {
            const std::string& path = tilemap.m_vTilesets[static_cast<size_t>(tileset)];
            const int spriteCount = CSpriteSystem::Get().GetSpriteCount(path);
            std::map<int, SSprite> spriteCache;
            for (const auto& [cell, tile] : tilemap.m_Tiles)
            {
                if (tile.m_Sprite.m_Tileset != tileset || tile.m_Sprite.m_Sprite < 0 ||
                    tile.m_Sprite.m_Sprite >= spriteCount)
                {
                    continue;
                }
                auto it = spriteCache.find(tile.m_Sprite.m_Sprite);
                if (it == spriteCache.end())
                {
                    it = spriteCache
                             .emplace(tile.m_Sprite.m_Sprite,
                                      CSpriteSystem::Get().GetSprite(path, tile.m_Sprite.m_Sprite))
                             .first;
                }
                const SSprite& sprite = it->second;
                if (!sprite.m_IsValid)
                {
                    continue;
                }
                if (sprite.m_Texture.id != batchTexture.id)
                {
                    FlushSprites(batchTexture);
                    batchTexture = sprite.m_Texture;
                }
                tilemaps::AppendTile(sprite, cell, tilemap.m_CellSize, tilemap.m_Color, world, m_vVertices);
            }
        }
    }

    void CSortedRenderer::FlushSprites(const Texture2D& texture)
    {
        if (m_vVertices.empty())
        {
            return;
        }
        BeginBlendMode(BLEND_ALPHA);
        DrawTexturedTriangles3D(texture, m_vVertices.data(), static_cast<int>(m_vVertices.size()));
        EndBlendMode();
        m_vVertices.clear();
    }
} // quark
