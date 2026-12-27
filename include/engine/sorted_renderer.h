#ifndef __ENGINE_SORTED_RENDERER_H__
#define __ENGINE_SORTED_RENDERER_H__

#include "QuarkCore/QuarkCore.hpp"
#include "engine/frustum.h"
#include "engine/tilemap_render_cache.h"

#include <cstdint>
#include <string>
#include <vector>

class CParticleSystemComponent;
class CScene;
class CSpriteRendererComponent;
class CTilemapComponent;

namespace quark
{
    struct SSortedItem
    {
        const CSpriteRendererComponent* m_pSprite = nullptr;
        const CParticleSystemComponent* m_pParticles = nullptr;
        const CTilemapComponent* m_pTilemap = nullptr;
        const std::string* m_pSpritePath = nullptr;
        int m_SpriteIndex = 0;
        int m_EntityIndex = -1;
        int m_LayerRank = 0;
        int m_OrderInLayer = 0;
        std::int64_t m_Depth = 0;
        Mat4 m_World;
    };

    class CSortedRenderer
    {
    public:
        static CSortedRenderer& Get();
        static std::vector<SSortedItem> Collect(const CScene& scene, const Camera3D& camera,
                                                std::uint32_t visibleLayers);

        void Render(const CScene& scene, const Camera3D& camera, std::uint32_t visibleLayers, const SFog3D& fog,
                    const SFrustum& frustum);

    private:
        static void DrawBatch(const Texture2D& texture, const std::vector<ColoredVertex3D>& vVertices, void* pUser);
        void FlushSprites(const Texture2D& texture);

        std::vector<ColoredVertex3D> m_vVertices;
        CTilemapRenderCache m_TilemapCache;
        SFog3D m_Fog;
        SLightMap3D m_LightMap;
    };
} // quark

#endif // __ENGINE_SORTED_RENDERER_H__
