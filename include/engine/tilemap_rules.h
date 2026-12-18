#ifndef __ENGINE_TILEMAP_RULES_H__
#define __ENGINE_TILEMAP_RULES_H__

#include "engine/tilemap_geometry.h"
#include "nlohmann/json.hpp"

#include <array>
#include <string>
#include <vector>

namespace quark
{
    enum class ETileNeighbor
    {
        DONT_CARE = 0,
        SAME = 1,
        NOT_SAME = 2
    };

    struct STileRule
    {
        std::array<ETileNeighbor, 8> m_aNeighbors = {};
        STileSprite m_Sprite;

        bool operator==(const STileRule& other) const = default;
    };

    struct SRuleTile
    {
        std::string m_Name = "Rule Tile";
        STileSprite m_Default;
        std::vector<STileRule> m_vRules;

        bool operator==(const SRuleTile& other) const = default;
    };

    namespace tilemaps
    {
        constexpr int NEIGHBOR_COUNT = 8;
        constexpr int BLOCK_SIZE = 3;
        constexpr std::array<STileCoord, NEIGHBOR_COUNT> NEIGHBOR_OFFSETS = {
            STileCoord{ -1, 1 }, STileCoord{ 0, 1 },   STileCoord{ 1, 1 },  STileCoord{ -1, 0 },
            STileCoord{ 1, 0 },  STileCoord{ -1, -1 }, STileCoord{ 0, -1 }, STileCoord{ 1, -1 },
        };

        STileSprite ResolveRuleTile(const SRuleTile& ruleTile, int ruleTileIndex, const TTileCells& tiles,
                                    const STileCoord& cell);
        bool CanMakeBlockRules(int topLeftSprite, int sheetColumns, int spriteCount);
        SRuleTile MakeBlockRuleTile(const std::string& name, int tileset, int topLeftSprite, int sheetColumns);
        nlohmann::json ToJson(const SRuleTile& ruleTile);
        SRuleTile RuleTileFromJson(const nlohmann::json& json);
    } // tilemaps
} // quark

#endif // __ENGINE_TILEMAP_RULES_H__
