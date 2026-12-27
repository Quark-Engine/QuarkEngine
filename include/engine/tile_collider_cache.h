#ifndef __ENGINE_TILE_COLLIDER_CACHE_H__
#define __ENGINE_TILE_COLLIDER_CACHE_H__

#include "QuarkCore/QuarkCore.hpp"
#include "engine/physics2d_geometry.h"
#include "engine/tilemap_geometry.h"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

class CTilemapComponent;

namespace quark::physics2d
{
    struct STilePiece
    {
        SShape m_Shape;
        SBounds m_Bounds;
    };

    class CTileColliderCache
    {
    public:
        struct SEntry
        {
            std::uint64_t m_Revision = 0;
            std::uint64_t m_LastUsedStep = 0;
            std::uint64_t m_ChangedStep = 0;
            Vec2 m_CellSize = { 0.0f, 0.0f };
            Vec2 m_Offset = { 0.0f, 0.0f };
            Mat4 m_World;
            std::vector<tilemaps::SCellRect> m_vRects;
            std::vector<STilePiece> m_vPieces;
            std::vector<SBounds> m_vGroupBounds;

            std::vector<int> FindPieces(const std::vector<SBounds>& vRegions) const;
        };

        const SEntry& GetEntry(int entityId, const CTilemapComponent& tilemap, const Vec2& offset, const Mat4& world);
        bool HasChanged(const SEntry& entry) const
        {
            return entry.m_ChangedStep == m_Step;
        }
        void EndStep();
        void Clear();
        std::size_t GetSize() const
        {
            return m_Entries.size();
        }

    private:
        static void BuildPieces(SEntry& entry);

        std::unordered_map<int, SEntry> m_Entries;
        std::uint64_t m_Step = 1;
    };
} // quark::physics2d

#endif // __ENGINE_TILE_COLLIDER_CACHE_H__
