#include "engine/tilemap_rules.h"

#include <algorithm>

namespace quark::tilemaps
{
    namespace
    {
        constexpr int TOP = 1;
        constexpr int LEFT = 3;
        constexpr int RIGHT = 4;
        constexpr int BOTTOM = 6;
        constexpr size_t MAX_RULES = 256;

        bool IsSameRuleTile(const TTileCells& tiles, const STileCoord& cell, int ruleTileIndex)
        {
            const auto it = tiles.find(cell);
            return it != tiles.end() && it->second.m_RuleTile == ruleTileIndex;
        }

        nlohmann::json SpriteToJson(const STileSprite& sprite)
        {
            return { sprite.m_Tileset, sprite.m_Sprite };
        }

        STileSprite SpriteFromJson(const nlohmann::json& json)
        {
            STileSprite sprite;
            if (json.is_array() && json.size() == 2 && json[0].is_number_integer() && json[1].is_number_integer())
            {
                sprite.m_Tileset = std::clamp(json[0].get<int>(), -1, MAX_TILE_INDEX);
                sprite.m_Sprite = std::clamp(json[1].get<int>(), 0, MAX_TILE_INDEX);
            }
            return sprite;
        }
    } // anonymous

    STileSprite ResolveRuleTile(const SRuleTile& ruleTile, int ruleTileIndex, const TTileCells& tiles,
                                const STileCoord& cell)
    {
        for (const STileRule& rule : ruleTile.m_vRules)
        {
            bool matches = true;
            for (int i = 0; i < NEIGHBOR_COUNT && matches; ++i)
            {
                const ETileNeighbor neighbor = rule.m_aNeighbors[static_cast<size_t>(i)];
                if (neighbor == ETileNeighbor::DONT_CARE)
                {
                    continue;
                }
                const STileCoord& offset = NEIGHBOR_OFFSETS[static_cast<size_t>(i)];
                const bool isSame =
                    IsSameRuleTile(tiles, { cell.m_X + offset.m_X, cell.m_Y + offset.m_Y }, ruleTileIndex);
                matches = isSame == (neighbor == ETileNeighbor::SAME);
            }
            if (matches)
            {
                return rule.m_Sprite;
            }
        }
        return ruleTile.m_Default;
    }

    bool CanMakeBlockRules(int topLeftSprite, int sheetColumns, int spriteCount)
    {
        return topLeftSprite >= 0 && sheetColumns >= BLOCK_SIZE &&
            topLeftSprite % sheetColumns + BLOCK_SIZE <= sheetColumns &&
            topLeftSprite + (BLOCK_SIZE - 1) * sheetColumns + BLOCK_SIZE - 1 < spriteCount;
    }

    SRuleTile MakeBlockRuleTile(const std::string& name, int tileset, int topLeftSprite, int sheetColumns)
    {
        SRuleTile ruleTile;
        ruleTile.m_Name = name;
        ruleTile.m_Default = { tileset, topLeftSprite + 1 };
        for (int row = 0; row < BLOCK_SIZE; ++row)
        {
            for (int column = 0; column < BLOCK_SIZE; ++column)
            {
                STileRule rule;
                const auto side = [](bool isEdge)
                {
                    return isEdge ? ETileNeighbor::NOT_SAME : ETileNeighbor::SAME;
                };
                rule.m_aNeighbors[TOP] = side(row == 0);
                rule.m_aNeighbors[BOTTOM] = side(row == BLOCK_SIZE - 1);
                rule.m_aNeighbors[LEFT] = side(column == 0);
                rule.m_aNeighbors[RIGHT] = side(column == BLOCK_SIZE - 1);
                rule.m_Sprite = { tileset, topLeftSprite + row * sheetColumns + column };
                ruleTile.m_vRules.push_back(rule);
            }
        }
        return ruleTile;
    }

    nlohmann::json ToJson(const SRuleTile& ruleTile)
    {
        nlohmann::json rules = nlohmann::json::array();
        for (const STileRule& rule : ruleTile.m_vRules)
        {
            nlohmann::json neighbors = nlohmann::json::array();
            for (const ETileNeighbor neighbor : rule.m_aNeighbors)
            {
                neighbors.push_back(static_cast<int>(neighbor));
            }
            rules.push_back({ { "neighbors", std::move(neighbors) }, { "sprite", SpriteToJson(rule.m_Sprite) } });
        }
        return { { "name", ruleTile.m_Name },
                 { "default", SpriteToJson(ruleTile.m_Default) },
                 { "rules", std::move(rules) } };
    }

    SRuleTile RuleTileFromJson(const nlohmann::json& json)
    {
        SRuleTile ruleTile;
        if (!json.is_object())
        {
            return ruleTile;
        }
        if (const auto it = json.find("name"); it != json.end() && it->is_string())
        {
            ruleTile.m_Name = it->get<std::string>();
        }
        if (const auto it = json.find("default"); it != json.end())
        {
            ruleTile.m_Default = SpriteFromJson(*it);
        }
        const auto rulesIt = json.find("rules");
        if (rulesIt == json.end() || !rulesIt->is_array())
        {
            return ruleTile;
        }
        for (const nlohmann::json& element : *rulesIt)
        {
            if (!element.is_object() || ruleTile.m_vRules.size() >= MAX_RULES)
            {
                continue;
            }
            STileRule rule;
            if (const auto it = element.find("sprite"); it != element.end())
            {
                rule.m_Sprite = SpriteFromJson(*it);
            }
            const auto neighborsIt = element.find("neighbors");
            if (neighborsIt != element.end() && neighborsIt->is_array() &&
                neighborsIt->size() == static_cast<size_t>(NEIGHBOR_COUNT))
            {
                for (int i = 0; i < NEIGHBOR_COUNT; ++i)
                {
                    const nlohmann::json& value = (*neighborsIt)[static_cast<size_t>(i)];
                    const int neighbor = value.is_number_integer() ? value.get<int>() : 0;
                    rule.m_aNeighbors[static_cast<size_t>(i)] =
                        neighbor >= 0 && neighbor <= static_cast<int>(ETileNeighbor::NOT_SAME)
                        ? static_cast<ETileNeighbor>(neighbor)
                        : ETileNeighbor::DONT_CARE;
                }
            }
            ruleTile.m_vRules.push_back(rule);
        }
        return ruleTile;
    }
} // quark::tilemaps
