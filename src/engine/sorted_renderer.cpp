#include "engine/sorted_renderer.h"

#include "component.h"
#include "engine/light_2d_renderer.h"
#include "engine/particle_emitter.h"
#include "engine/particle_system.h"
#include "engine/sorting_layers.h"
#include "engine/sprite_geometry.h"
#include "engine/sprite_system.h"
#include "engine/transform.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <array>
#include <cmath>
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
        vItems.reserve(scene.m_vEntities.size());
        SWorldMatrixCache worlds;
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
            item.m_World = ComposeWorld(scene, i, worlds);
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
                item.m_pSpritePath = &pSprite->m_Sprite;
                item.m_SpriteIndex = pSprite->m_SpriteIndex;
                add(pSprite->m_SortingLayerId, pSprite->m_OrderInLayer);
                item.m_pSprite = nullptr;
                item.m_pSpritePath = nullptr;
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
        struct SSortKey
        {
            int m_LayerRank;
            int m_OrderInLayer;
            std::int64_t m_Depth;
            int m_Item;
        };
        std::vector<SSortKey> vKeys;
        vKeys.reserve(vItems.size());
        for (size_t i = 0; i < vItems.size(); ++i)
        {
            const SSortedItem& item = vItems[i];
            vKeys.push_back({ item.m_LayerRank, item.m_OrderInLayer, item.m_Depth, static_cast<int>(i) });
        }
        std::stable_sort(vKeys.begin(), vKeys.end(),
                         [](const SSortKey& left, const SSortKey& right)
                         {
                             return std::tie(left.m_LayerRank, left.m_OrderInLayer, right.m_Depth) <
                                 std::tie(right.m_LayerRank, right.m_OrderInLayer, left.m_Depth);
                         });
        std::vector<SSortedItem> vSorted;
        vSorted.reserve(vItems.size());
        for (const SSortKey& key : vKeys)
        {
            vSorted.push_back(vItems[static_cast<size_t>(key.m_Item)]);
        }
        return vSorted;
    }

    void CSortedRenderer::Render(const CScene& scene, const Camera3D& camera, std::uint32_t visibleLayers,
                                 const SFog3D& fog, const SFrustum& frustum)
    {
        m_Fog = fog;
        CSpriteSystem::Get().ApplyPendingReload();
        Texture2D batchTexture = {};
        m_LightMap = {};
        for (const SSortedItem& item : Collect(scene, camera, visibleLayers))
        {
            if (item.m_pParticles)
            {
                FlushSprites(batchTexture);
                CParticleSystem::Get().Render(*item.m_pParticles, item.m_World, camera, fog);
                continue;
            }
            if (item.m_pTilemap)
            {
                FlushSprites(batchTexture);
                m_LightMap = item.m_pTilemap->m_IsLit
                    ? CLight2DRenderer::Get().GetLightMap(item.m_pTilemap->m_SortingLayerId)
                    : SLightMap3D{};
                PushMatrix();
                MultMatrix(item.m_World);
                m_TilemapCache.Draw(*item.m_pTilemap, item.m_World, frustum, GetTime(), &CSortedRenderer::DrawBatch,
                                    this);
                PopMatrix();
                continue;
            }
            const SSprite sprite = CSpriteSystem::Get().GetSprite(*item.m_pSpritePath, item.m_SpriteIndex);
            if (!sprite.m_IsValid)
            {
                continue;
            }
            const CSpriteRendererComponent& component = *item.m_pSprite;
            const std::array<Vec3, 4> aCorners =
                sprites::WorldCorners(sprite, component.m_FlipX, component.m_FlipY, item.m_World);
            if (!IntersectsAabb(frustum, BoundsOfCorners(aCorners)))
            {
                continue;
            }
            const SLightMap3D lightMap =
                component.m_IsLit ? CLight2DRenderer::Get().GetLightMap(component.m_SortingLayerId) : SLightMap3D{};
            if (sprite.m_Texture.id != batchTexture.id || lightMap.m_Texture.id != m_LightMap.m_Texture.id)
            {
                FlushSprites(batchTexture);
                batchTexture = sprite.m_Texture;
                m_LightMap = lightMap;
            }
            sprites::AppendQuad(sprite, aCorners, component.m_FlipX, component.m_FlipY, component.m_Color, m_vVertices);
        }
        FlushSprites(batchTexture);
        m_TilemapCache.EndFrame();
        CLight2DRenderer::Get().EndView();
    }

    void CSortedRenderer::DrawBatch(const Texture2D& texture, const std::vector<ColoredVertex3D>& vVertices,
                                    void* pUser)
    {
        const CSortedRenderer& renderer = *static_cast<const CSortedRenderer*>(pUser);
        BeginBlendMode(BLEND_ALPHA);
        DrawTexturedTriangles3D(texture, vVertices.data(), static_cast<int>(vVertices.size()), renderer.m_Fog,
                                renderer.m_LightMap);
        EndBlendMode();
    }

    void CSortedRenderer::FlushSprites(const Texture2D& texture)
    {
        if (m_vVertices.empty())
        {
            return;
        }
        BeginBlendMode(BLEND_ALPHA);
        DrawTexturedTriangles3D(texture, m_vVertices.data(), static_cast<int>(m_vVertices.size()), m_Fog, m_LightMap);
        EndBlendMode();
        m_vVertices.clear();
    }
} // quark
