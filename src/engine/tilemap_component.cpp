#include "component.h"

#include "engine/json_fields.h"

#include <algorithm>
#include <iterator>
#include <string>
#include <vector>

namespace
{
    constexpr size_t MAX_TILESETS = 64;
    constexpr size_t MAX_RULE_TILES = 256;
    constexpr size_t MAX_ANIMATIONS = 256;

    bool IsIntegerArray(const nlohmann::json& json)
    {
        return json.is_array() &&
            std::all_of(json.begin(), json.end(),
                        [](const nlohmann::json& element)
                        {
                            return element.is_number_integer();
                        });
    }
} // anonymous

std::atomic<std::uint64_t> CTilemapComponent::s_RevisionCounter = 0;

std::uint64_t CTilemapComponent::NextRevision()
{
    return ++s_RevisionCounter;
}

void CTilemapComponent::MarkChanged()
{
    m_Revision = NextRevision();
    m_LayoutRevision = m_Revision;
    m_ChunkRevisions.clear();
}

void CTilemapComponent::MarkAreaChanged(const quark::STileCoord& cell)
{
    m_Revision = NextRevision();
    for (int y = cell.m_Y - 1; y <= cell.m_Y + 1; ++y)
    {
        for (int x = cell.m_X - 1; x <= cell.m_X + 1; ++x)
        {
            m_ChunkRevisions[quark::tilemaps::ChunkOf({ x, y })] = m_Revision;
        }
    }
}

void CTilemapComponent::ClearTiles()
{
    m_Tiles.clear();
    MarkChanged();
}

const quark::STile* CTilemapComponent::FindTile(const quark::STileCoord& cell) const
{
    const auto it = m_Tiles.find(cell);
    return it != m_Tiles.end() ? &it->second : nullptr;
}

bool CTilemapComponent::IsValidTile(const quark::STile& tile) const
{
    if (tile.IsRuleTile())
    {
        return tile.m_RuleTile < static_cast<int>(m_vRuleTiles.size());
    }
    return tile.m_RuleTile == quark::tilemaps::NO_RULE_TILE && tile.m_Sprite.m_Tileset >= 0 &&
        tile.m_Sprite.m_Tileset < static_cast<int>(m_vTilesets.size()) && tile.m_Sprite.m_Sprite >= 0 &&
        tile.m_Sprite.m_Sprite <= quark::tilemaps::MAX_TILE_INDEX &&
        (tile.m_Sprite.m_Transform & ~quark::tilemaps::TRANSFORM_MASK) == 0;
}

bool CTilemapComponent::SetTile(const quark::STileCoord& cell, const quark::STile& tile)
{
    if (!IsValidTile(tile))
    {
        return false;
    }
    const quark::STileCoord clamped = quark::tilemaps::ClampCell(cell);
    const auto it = m_Tiles.find(clamped);
    if (it != m_Tiles.end() && it->second.IsSameKind(tile))
    {
        return false;
    }
    m_Tiles[clamped] = tile;
    RefreshAround(clamped);
    MarkAreaChanged(clamped);
    return true;
}

bool CTilemapComponent::EraseTile(const quark::STileCoord& cell)
{
    const quark::STileCoord clamped = quark::tilemaps::ClampCell(cell);
    if (m_Tiles.erase(clamped) == 0)
    {
        return false;
    }
    RefreshAround(clamped);
    MarkAreaChanged(clamped);
    return true;
}

void CTilemapComponent::RefreshAround(const quark::STileCoord& cell)
{
    for (int y = cell.m_Y - 1; y <= cell.m_Y + 1; ++y)
    {
        for (int x = cell.m_X - 1; x <= cell.m_X + 1; ++x)
        {
            const auto it = m_Tiles.find({ x, y });
            if (it != m_Tiles.end() && it->second.IsRuleTile())
            {
                const int ruleTile = it->second.m_RuleTile;
                it->second.m_Sprite = quark::tilemaps::ResolveRuleTile(m_vRuleTiles[static_cast<size_t>(ruleTile)],
                                                                       ruleTile, m_Tiles, { x, y });
            }
        }
    }
}

void CTilemapComponent::RefreshRuleTiles()
{
    for (auto it = m_Tiles.begin(); it != m_Tiles.end();)
    {
        it = it->second.IsRuleTile() && it->second.m_RuleTile >= static_cast<int>(m_vRuleTiles.size())
            ? m_Tiles.erase(it)
            : std::next(it);
    }
    for (auto& [cell, tile] : m_Tiles)
    {
        if (tile.IsRuleTile())
        {
            tile.m_Sprite = quark::tilemaps::ResolveRuleTile(m_vRuleTiles[static_cast<size_t>(tile.m_RuleTile)],
                                                             tile.m_RuleTile, m_Tiles, cell);
        }
    }
    MarkChanged();
}

void CTilemapComponent::RemoveTileset(int tileset)
{
    if (tileset < 0 || tileset >= static_cast<int>(m_vTilesets.size()))
    {
        return;
    }
    m_vTilesets.erase(m_vTilesets.begin() + tileset);
    const auto shift = [tileset](quark::STileSprite& sprite)
    {
        if (sprite.m_Tileset == tileset)
        {
            sprite.m_Tileset = -1;
        }
        else if (sprite.m_Tileset > tileset)
        {
            --sprite.m_Tileset;
        }
    };
    for (quark::STileAnimation& animation : m_vAnimations)
    {
        shift(animation.m_First);
    }
    std::erase_if(m_vAnimations,
                  [](const quark::STileAnimation& animation)
                  {
                      return animation.m_First.m_Tileset < 0;
                  });
    for (quark::SRuleTile& ruleTile : m_vRuleTiles)
    {
        shift(ruleTile.m_Default);
        for (quark::STileRule& rule : ruleTile.m_vRules)
        {
            shift(rule.m_Sprite);
        }
    }
    for (auto it = m_Tiles.begin(); it != m_Tiles.end();)
    {
        if (it->second.IsRuleTile())
        {
            ++it;
            continue;
        }
        shift(it->second.m_Sprite);
        it = it->second.m_Sprite.m_Tileset < 0 ? m_Tiles.erase(it) : std::next(it);
    }
    RefreshRuleTiles();
}

void CTilemapComponent::RemoveRuleTile(int ruleTile)
{
    if (ruleTile < 0 || ruleTile >= static_cast<int>(m_vRuleTiles.size()))
    {
        return;
    }
    m_vRuleTiles.erase(m_vRuleTiles.begin() + ruleTile);
    for (auto it = m_Tiles.begin(); it != m_Tiles.end();)
    {
        if (it->second.m_RuleTile == ruleTile)
        {
            it = m_Tiles.erase(it);
            continue;
        }
        if (it->second.m_RuleTile > ruleTile)
        {
            --it->second.m_RuleTile;
        }
        ++it;
    }
    RefreshRuleTiles();
}

void CTilemapComponent::Serialize(nlohmann::json& json) const
{
    json["tilesets"] = m_vTilesets;
    nlohmann::json ruleTiles = nlohmann::json::array();
    for (const quark::SRuleTile& ruleTile : m_vRuleTiles)
    {
        ruleTiles.push_back(quark::tilemaps::ToJson(ruleTile));
    }
    json["rule_tiles"] = std::move(ruleTiles);
    nlohmann::json animations = nlohmann::json::array();
    for (const quark::STileAnimation& animation : m_vAnimations)
    {
        animations.push_back(quark::tilemaps::ToJson(animation));
    }
    json["animations"] = std::move(animations);
    json["cell_size"] = { m_CellSize.x, m_CellSize.y };
    json["color"] = { m_Color.r, m_Color.g, m_Color.b, m_Color.a };
    json["lit"] = m_IsLit;
    quark::CSortingLayers::Get().WriteLayer(json, m_SortingLayerId);
    json["order_in_layer"] = m_OrderInLayer;
    nlohmann::json tiles = nlohmann::json::array();
    for (const auto& [cell, tile] : m_Tiles)
    {
        if (tile.IsRuleTile())
        {
            tiles.push_back({ cell.m_X, cell.m_Y, -1, tile.m_RuleTile });
        }
        else if (tile.m_Sprite.m_Transform != 0)
        {
            tiles.push_back(
                { cell.m_X, cell.m_Y, tile.m_Sprite.m_Tileset, tile.m_Sprite.m_Sprite, tile.m_Sprite.m_Transform });
        }
        else
        {
            tiles.push_back({ cell.m_X, cell.m_Y, tile.m_Sprite.m_Tileset, tile.m_Sprite.m_Sprite });
        }
    }
    json["tiles"] = std::move(tiles);
}

void CTilemapComponent::Deserialize(const nlohmann::json& json)
{
    using namespace quark::json_fields;
    if (const auto it = json.find("tilesets"); it != json.end() && it->is_array())
    {
        m_vTilesets.clear();
        for (const nlohmann::json& tileset : *it)
        {
            if (m_vTilesets.size() < MAX_TILESETS)
            {
                m_vTilesets.push_back(tileset.is_string() ? tileset.get<std::string>() : std::string());
            }
        }
    }
    else if (const auto legacyIt = json.find("tileset"); legacyIt != json.end() && legacyIt->is_string())
    {
        m_vTilesets = { legacyIt->get<std::string>() };
    }
    if (const auto it = json.find("rule_tiles"); it != json.end() && it->is_array())
    {
        m_vRuleTiles.clear();
        for (const nlohmann::json& ruleTile : *it)
        {
            if (m_vRuleTiles.size() < MAX_RULE_TILES)
            {
                m_vRuleTiles.push_back(quark::tilemaps::RuleTileFromJson(ruleTile));
            }
        }
    }
    if (const auto it = json.find("animations"); it != json.end() && it->is_array())
    {
        m_vAnimations.clear();
        for (const nlohmann::json& animation : *it)
        {
            if (m_vAnimations.size() < MAX_ANIMATIONS)
            {
                m_vAnimations.push_back(quark::tilemaps::AnimationFromJson(animation));
            }
        }
    }
    Read(json, "cell_size", m_CellSize);
    Read(json, "color", m_Color);
    Read(json, "lit", m_IsLit);
    m_SortingLayerId = quark::CSortingLayers::Get().ReadLayer(json);
    Read(json, "order_in_layer", m_OrderInLayer);
    m_CellSize = quark::tilemaps::ClampCellSize(m_CellSize);
    const auto it = json.find("tiles");
    if (it == json.end() || !it->is_array())
    {
        RefreshRuleTiles();
        return;
    }
    m_Tiles.clear();
    for (const nlohmann::json& element : *it)
    {
        if (!IsIntegerArray(element) || element.size() < 3 || element.size() > 5)
        {
            continue;
        }
        const quark::STileCoord cell = quark::tilemaps::ClampCell({ element[0].get<int>(), element[1].get<int>() });
        quark::STile tile;
        if (element.size() == 3)
        {
            tile.m_Sprite = { 0, element[2].get<int>() };
        }
        else if (element[2].get<int>() < 0)
        {
            tile.m_RuleTile = element[3].get<int>();
        }
        else
        {
            const int transform = element.size() == 5 ? element[4].get<int>() & quark::tilemaps::TRANSFORM_MASK : 0;
            tile.m_Sprite = { element[2].get<int>(), element[3].get<int>(), transform };
        }
        if (IsValidTile(tile))
        {
            m_Tiles[cell] = tile;
        }
    }
    RefreshRuleTiles();
}
