#include "engine/tile_collider_cache.h"

#include "component.h"

#include <algorithm>
#include <iterator>

namespace quark::physics2d
{
    namespace
    {
        constexpr std::uint64_t UNUSED_STEPS_BEFORE_EVICTION = 120;
        constexpr std::size_t PIECES_PER_GROUP = 32;

        bool IsSameMatrix(const Mat4& first, const Mat4& second)
        {
            return std::equal(std::begin(first.m), std::end(first.m), std::begin(second.m));
        }

        bool IsSameVector(const Vec2& first, const Vec2& second)
        {
            return first.x == second.x && first.y == second.y;
        }
    } // anonymous

    std::vector<int> CTileColliderCache::SEntry::FindPieces(const std::vector<SBounds>& vRegions) const
    {
        std::vector<int> vFound;
        for (const SBounds& region : vRegions)
        {
            for (std::size_t group = 0; group < m_vGroupBounds.size(); ++group)
            {
                if (!BoundsOverlap(m_vGroupBounds[group], region))
                {
                    continue;
                }
                const std::size_t begin = group * PIECES_PER_GROUP;
                const std::size_t end = std::min(begin + PIECES_PER_GROUP, m_vPieces.size());
                for (std::size_t piece = begin; piece < end; ++piece)
                {
                    if (BoundsOverlap(m_vPieces[piece].m_Bounds, region))
                    {
                        vFound.push_back(static_cast<int>(piece));
                    }
                }
            }
        }
        std::sort(vFound.begin(), vFound.end());
        vFound.erase(std::unique(vFound.begin(), vFound.end()), vFound.end());
        return vFound;
    }

    const CTileColliderCache::SEntry& CTileColliderCache::GetEntry(int entityId, const CTilemapComponent& tilemap,
                                                                   const Vec2& offset, const Mat4& world)
    {
        const auto [it, isNew] = m_Entries.try_emplace(entityId);
        SEntry& entry = it->second;
        entry.m_LastUsedStep = m_Step;
        const bool hasNewTiles = isNew || entry.m_Revision != tilemap.GetRevision();
        if (hasNewTiles)
        {
            entry.m_Revision = tilemap.GetRevision();
            entry.m_vRects = tilemaps::MergeCells(tilemap.m_Tiles);
        }
        if (hasNewTiles || !IsSameVector(entry.m_CellSize, tilemap.m_CellSize) ||
            !IsSameVector(entry.m_Offset, offset) || !IsSameMatrix(entry.m_World, world))
        {
            entry.m_CellSize = tilemap.m_CellSize;
            entry.m_Offset = offset;
            entry.m_World = world;
            entry.m_ChangedStep = isNew ? 0 : m_Step;
            BuildPieces(entry);
        }
        return entry;
    }

    void CTileColliderCache::BuildPieces(SEntry& entry)
    {
        entry.m_vPieces.clear();
        entry.m_vGroupBounds.clear();
        entry.m_vPieces.reserve(entry.m_vRects.size());
        for (const tilemaps::SCellRect& rect : entry.m_vRects)
        {
            STilePiece piece;
            piece.m_Shape = MakeWorldQuad(tilemaps::RectCorners(rect, entry.m_CellSize, entry.m_Offset, entry.m_World));
            if (piece.m_Shape.m_PointCount == 0)
            {
                continue;
            }
            piece.m_Bounds = ComputeBounds(piece.m_Shape);
            if (entry.m_vPieces.size() % PIECES_PER_GROUP == 0)
            {
                entry.m_vGroupBounds.push_back(piece.m_Bounds);
            }
            entry.m_vGroupBounds.back() = MergeBounds(entry.m_vGroupBounds.back(), piece.m_Bounds);
            entry.m_vPieces.push_back(piece);
        }
    }

    void CTileColliderCache::EndStep()
    {
        ++m_Step;
        std::erase_if(m_Entries,
                      [this](const auto& entry)
                      {
                          return m_Step - entry.second.m_LastUsedStep > UNUSED_STEPS_BEFORE_EVICTION;
                      });
    }

    void CTileColliderCache::Clear()
    {
        m_Entries.clear();
    }
} // quark::physics2d
