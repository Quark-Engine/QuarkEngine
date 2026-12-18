#ifndef __ENGINE_SORTED_RENDERER_H__
#define __ENGINE_SORTED_RENDERER_H__

#include "QuarkCore/QuarkCore.hpp"

#include <cstdint>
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

        void Render(const CScene& scene, const Camera3D& camera, std::uint32_t visibleLayers);

    private:
        void FlushSprites(const Texture2D& texture);
        void AppendTilemap(const CTilemapComponent& tilemap, const Mat4& world, Texture2D& batchTexture);

        std::vector<ColoredVertex3D> m_vVertices;
    };
} // quark

#endif // __ENGINE_SORTED_RENDERER_H__
