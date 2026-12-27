#include "engine/tilemap_render_cache.h"

#include "component.h"
#include "engine/sprite_system.h"

#include <iterator>

namespace quark
{
    namespace
    {
        constexpr std::uint64_t UNUSED_FRAMES_BEFORE_EVICTION = 120;

        bool IsSameColor(const Color& left, const Color& right)
        {
            return left.r == right.r && left.g == right.g && left.b == right.b && left.a == right.a;
        }
    } // anonymous

    bool CTilemapRenderCache::IsChunkVisible(const STileCoord& chunk, const Vec2& cellSize, const Mat4& world,
                                             const SFrustum& frustum)
    {
        const int minX = chunk.m_X * tilemaps::CHUNK_SIZE;
        const int minY = chunk.m_Y * tilemaps::CHUNK_SIZE;
        const tilemaps::SCellRect cells = { minX, minY, minX + tilemaps::CHUNK_SIZE, minY + tilemaps::CHUNK_SIZE };
        return IntersectsAabb(frustum, BoundsOfCorners(tilemaps::RectCorners(cells, cellSize, { 0.0f, 0.0f }, world)));
    }

    void CTilemapRenderCache::Draw(const CTilemapComponent& tilemap, const Mat4& world, const SFrustum& frustum,
                                   double time, FDrawBatch pfnDrawBatch, void* pUser)
    {
        SEntry& entry = m_Entries[&tilemap];
        entry.m_LastUsedFrame = m_Frame;
        if (NeedsFullRebuild(entry, tilemap))
        {
            RebuildAll(entry, tilemap);
        }
        else if (entry.m_Revision != tilemap.GetRevision())
        {
            for (const auto& [chunk, revision] : tilemap.GetChunkRevisions())
            {
                const auto it = entry.m_Chunks.find(chunk);
                if (it == entry.m_Chunks.end() || it->second.m_Revision != revision)
                {
                    RebuildChunk(entry, tilemap, chunk, revision);
                }
            }
            entry.m_Revision = tilemap.GetRevision();
        }

        std::vector<const SChunk*> vVisibleChunks;
        for (const auto& [coord, chunk] : entry.m_Chunks)
        {
            if (IsChunkVisible(coord, tilemap.m_CellSize, world, frustum))
            {
                vVisibleChunks.push_back(&chunk);
            }
        }
        std::vector<ColoredVertex3D> vBatch;
        for (std::size_t tileset = 0; tileset < entry.m_vTextures.size(); ++tileset)
        {
            vBatch.clear();
            for (const SChunk* pChunk : vVisibleChunks)
            {
                if (tileset < pChunk->m_vVerticesByTileset.size())
                {
                    const std::vector<ColoredVertex3D>& vVertices = pChunk->m_vVerticesByTileset[tileset];
                    vBatch.insert(vBatch.end(), vVertices.begin(), vVertices.end());
                }
                for (const SAnimatedCell& animated : pChunk->m_vAnimatedCells)
                {
                    if (animated.m_Sprite.m_Tileset == static_cast<int>(tileset))
                    {
                        const STileAnimation& animation =
                            entry.m_vAnimations[static_cast<std::size_t>(animated.m_Animation)];
                        AppendSprite(entry, vBatch, tilemap, animated.m_Cell,
                                     tilemaps::AnimationFrame(animation, animated.m_Sprite, time));
                    }
                }
            }
            if (!vBatch.empty())
            {
                pfnDrawBatch(entry.m_vTextures[tileset], vBatch, pUser);
            }
        }
    }

    void CTilemapRenderCache::EndFrame()
    {
        ++m_Frame;
        m_RebuiltChunks = 0;
        for (auto it = m_Entries.begin(); it != m_Entries.end();)
        {
            it = m_Frame - it->second.m_LastUsedFrame > UNUSED_FRAMES_BEFORE_EVICTION ? m_Entries.erase(it)
                                                                                      : std::next(it);
        }
    }

    void CTilemapRenderCache::Unload()
    {
        m_Entries.clear();
        m_RebuiltChunks = 0;
    }

    bool CTilemapRenderCache::NeedsFullRebuild(const SEntry& entry, const CTilemapComponent& tilemap) const
    {
        return entry.m_LayoutRevision != tilemap.GetLayoutRevision() ||
            entry.m_SpriteGeneration != CSpriteSystem::Get().GetGeneration() ||
            entry.m_CellSize.x != tilemap.m_CellSize.x || entry.m_CellSize.y != tilemap.m_CellSize.y ||
            !IsSameColor(entry.m_Color, tilemap.m_Color) || entry.m_vTilesets != tilemap.m_vTilesets ||
            entry.m_vAnimations != tilemap.m_vAnimations;
    }

    void CTilemapRenderCache::RebuildAll(SEntry& entry, const CTilemapComponent& tilemap)
    {
        entry.m_LayoutRevision = tilemap.GetLayoutRevision();
        entry.m_Revision = tilemap.GetRevision();
        entry.m_SpriteGeneration = CSpriteSystem::Get().GetGeneration();
        entry.m_CellSize = tilemap.m_CellSize;
        entry.m_Color = tilemap.m_Color;
        entry.m_vTilesets = tilemap.m_vTilesets;
        entry.m_vAnimations = tilemap.m_vAnimations;
        entry.m_vTextures.assign(tilemap.m_vTilesets.size(), Texture2D{});
        entry.m_Chunks.clear();
        for (const auto& [cell, tile] : tilemap.m_Tiles)
        {
            const STileCoord chunkCoord = tilemaps::ChunkOf(cell);
            SChunk& chunk = entry.m_Chunks[chunkCoord];
            AppendCell(entry, chunk, tilemap, cell, tile);
        }
        for (auto& [chunkCoord, chunk] : entry.m_Chunks)
        {
            const auto revisionIt = tilemap.GetChunkRevisions().find(chunkCoord);
            chunk.m_Revision = revisionIt != tilemap.GetChunkRevisions().end() ? revisionIt->second : 0;
        }
        m_RebuiltChunks += entry.m_Chunks.size();
    }

    void CTilemapRenderCache::RebuildChunk(SEntry& entry, const CTilemapComponent& tilemap, const STileCoord& chunk,
                                           std::uint64_t revision)
    {
        SChunk rebuilt;
        rebuilt.m_Revision = revision;
        const int firstX = chunk.m_X * tilemaps::CHUNK_SIZE;
        const int firstY = chunk.m_Y * tilemaps::CHUNK_SIZE;
        for (int x = firstX; x < firstX + tilemaps::CHUNK_SIZE; ++x)
        {
            for (auto it = tilemap.m_Tiles.lower_bound({ x, firstY });
                 it != tilemap.m_Tiles.end() && it->first.m_X == x && it->first.m_Y < firstY + tilemaps::CHUNK_SIZE;
                 ++it)
            {
                AppendCell(entry, rebuilt, tilemap, it->first, it->second);
            }
        }
        entry.m_Chunks[chunk] = std::move(rebuilt);
        ++m_RebuiltChunks;
    }

    void CTilemapRenderCache::AppendCell(SEntry& entry, SChunk& chunk, const CTilemapComponent& tilemap,
                                         const STileCoord& cell, const STile& tile)
    {
        const int tileset = tile.m_Sprite.m_Tileset;
        if (tileset < 0 || tileset >= static_cast<int>(tilemap.m_vTilesets.size()))
        {
            return;
        }
        const int animation = tilemaps::FindAnimation(entry.m_vAnimations, tile.m_Sprite);
        if (animation >= 0)
        {
            std::vector<ColoredVertex3D> vProbe;
            if (AppendSprite(entry, vProbe, tilemap, cell, tile.m_Sprite))
            {
                chunk.m_vAnimatedCells.push_back({ cell, tile.m_Sprite, animation });
            }
            return;
        }
        const std::size_t index = static_cast<std::size_t>(tileset);
        if (chunk.m_vVerticesByTileset.size() <= index)
        {
            chunk.m_vVerticesByTileset.resize(index + 1);
        }
        AppendSprite(entry, chunk.m_vVerticesByTileset[index], tilemap, cell, tile.m_Sprite);
    }

    bool CTilemapRenderCache::AppendSprite(SEntry& entry, std::vector<ColoredVertex3D>& vVertices,
                                           const CTilemapComponent& tilemap, const STileCoord& cell,
                                           const STileSprite& sprite)
    {
        if (sprite.m_Tileset < 0 || sprite.m_Tileset >= static_cast<int>(tilemap.m_vTilesets.size()) ||
            sprite.m_Sprite < 0)
        {
            return false;
        }
        const std::string& path = tilemap.m_vTilesets[static_cast<std::size_t>(sprite.m_Tileset)];
        if (sprite.m_Sprite >= CSpriteSystem::Get().GetSpriteCount(path))
        {
            return false;
        }
        const SSprite resolved = CSpriteSystem::Get().GetSprite(path, sprite.m_Sprite);
        if (!resolved.m_IsValid)
        {
            return false;
        }
        entry.m_vTextures[static_cast<std::size_t>(sprite.m_Tileset)] = resolved.m_Texture;
        tilemaps::AppendTile(resolved, cell, tilemap.m_CellSize, sprite.m_Transform, tilemap.m_Color, MatrixIdentity(),
                             vVertices);
        return true;
    }
} // quark
