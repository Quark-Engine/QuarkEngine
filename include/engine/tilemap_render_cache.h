#ifndef __ENGINE_TILEMAP_RENDER_CACHE_H__
#define __ENGINE_TILEMAP_RENDER_CACHE_H__

#include "QuarkCore/QuarkCore.hpp"
#include "engine/frustum.h"
#include "engine/tilemap_geometry.h"
#include "engine/tilemap_rules.h"

#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

class CTilemapComponent;

namespace quark
{
    class CTilemapRenderCache
    {
    public:
        using FDrawBatch = void (*)(const Texture2D& texture, const std::vector<ColoredVertex3D>& vVertices,
                                    void* pUser);

        void Draw(const CTilemapComponent& tilemap, const Mat4& world, const SFrustum& frustum, double time,
                  FDrawBatch pfnDrawBatch, void* pUser);
        void EndFrame();
        void Unload();
        std::size_t GetRebuiltChunkCount() const
        {
            return m_RebuiltChunks;
        }
        static bool IsChunkVisible(const STileCoord& chunk, const Vec2& cellSize, const Mat4& world,
                                   const SFrustum& frustum);

    private:
        struct SAnimatedCell
        {
            STileCoord m_Cell;
            STileSprite m_Sprite;
            int m_Animation = -1;
        };

        struct SChunk
        {
            std::uint64_t m_Revision = 0;
            std::vector<std::vector<ColoredVertex3D>> m_vVerticesByTileset;
            std::vector<SAnimatedCell> m_vAnimatedCells;
        };

        struct SEntry
        {
            std::uint64_t m_LayoutRevision = 0;
            std::uint64_t m_Revision = 0;
            std::uint64_t m_SpriteGeneration = 0;
            Vec2 m_CellSize = {};
            Color m_Color = {};
            std::vector<std::string> m_vTilesets;
            std::vector<STileAnimation> m_vAnimations;
            std::vector<Texture2D> m_vTextures;
            std::map<STileCoord, SChunk> m_Chunks;
            std::uint64_t m_LastUsedFrame = 0;
        };

        bool NeedsFullRebuild(const SEntry& entry, const CTilemapComponent& tilemap) const;
        void RebuildAll(SEntry& entry, const CTilemapComponent& tilemap);
        void RebuildChunk(SEntry& entry, const CTilemapComponent& tilemap, const STileCoord& chunk,
                          std::uint64_t revision);
        void AppendCell(SEntry& entry, SChunk& chunk, const CTilemapComponent& tilemap, const STileCoord& cell,
                        const STile& tile);
        static bool AppendSprite(SEntry& entry, std::vector<ColoredVertex3D>& vVertices,
                                 const CTilemapComponent& tilemap, const STileCoord& cell, const STileSprite& sprite);

        std::unordered_map<const CTilemapComponent*, SEntry> m_Entries;
        std::uint64_t m_Frame = 0;
        std::size_t m_RebuiltChunks = 0;
    };
} // quark

#endif // __ENGINE_TILEMAP_RENDER_CACHE_H__
