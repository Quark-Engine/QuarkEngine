#ifndef __ENGINE_TILE_EDGE_CACHE_H__
#define __ENGINE_TILE_EDGE_CACHE_H__

#include "engine/light_2d_geometry.h"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

class CTilemapComponent;

namespace quark
{
    class CTileEdgeCache
    {
    public:
        const std::vector<SEdge2D>& GetEdges(const CTilemapComponent& tilemap);
        void EndFrame();
        void Clear();
        std::size_t GetSize() const
        {
            return m_Entries.size();
        }

    private:
        struct SEntry
        {
            std::vector<SEdge2D> m_vEdges;
            std::uint64_t m_LastUsedFrame = 0;
        };

        std::unordered_map<std::uint64_t, SEntry> m_Entries;
        std::uint64_t m_Frame = 0;
    };
} // quark

#endif // __ENGINE_TILE_EDGE_CACHE_H__
