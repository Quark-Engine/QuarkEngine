#include "engine/tile_edge_cache.h"

#include "component.h"

namespace quark
{
    namespace
    {
        constexpr std::uint64_t UNUSED_FRAMES_BEFORE_EVICTION = 120;
    } // anonymous

    const std::vector<SEdge2D>& CTileEdgeCache::GetEdges(const CTilemapComponent& tilemap)
    {
        const auto [it, isNew] = m_Entries.try_emplace(tilemap.GetRevision());
        if (isNew)
        {
            it->second.m_vEdges = lights_2d::BuildTileEdges(tilemap.m_Tiles);
        }
        it->second.m_LastUsedFrame = m_Frame;
        return it->second.m_vEdges;
    }

    void CTileEdgeCache::EndFrame()
    {
        ++m_Frame;
        std::erase_if(m_Entries,
                      [this](const auto& entry)
                      {
                          return m_Frame - entry.second.m_LastUsedFrame > UNUSED_FRAMES_BEFORE_EVICTION;
                      });
    }

    void CTileEdgeCache::Clear()
    {
        m_Entries.clear();
    }
} // quark
