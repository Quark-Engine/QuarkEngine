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
            if ((!drawSprite && !drawParticles) || !IsLayerVisible(visibleLayers, entity))
            {
                continue;
            }
            SSortedItem item;
            item.m_EntityIndex = i;
            item.m_World = ComposeWorld(scene, i);
            const Vec3 origin = { item.m_World.m[12], item.m_World.m[13], item.m_World.m[14] };
            item.m_Depth = std::llround((origin - camera.position).dot(forward) * DEPTH_STEPS_PER_UNIT);
            const auto add = [&vItems, &item](const std::string& layer, int order)
            {
                item.m_LayerRank = CSortingLayers::Get().GetRank(layer);
                item.m_OrderInLayer = order;
                vItems.push_back(item);
            };
            if (drawSprite)
            {
                item.m_pSprite = pSprite;
                add(pSprite->m_SortingLayer, pSprite->m_OrderInLayer);
                item.m_pSprite = nullptr;
            }
            if (drawParticles)
            {
                item.m_pParticles = pParticles;
                add(pParticles->m_Settings.m_Renderer.m_SortingLayer, pParticles->m_Settings.m_Renderer.m_OrderInLayer);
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
