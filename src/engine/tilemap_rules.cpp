#include "engine/tilemap_rules.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace quark::tilemaps
{
    namespace
    {
        constexpr int TOP_LEFT = 0;
        constexpr int TOP = 1;
        constexpr int TOP_RIGHT = 2;
        constexpr int LEFT = 3;
        constexpr int RIGHT = 4;
        constexpr int BOTTOM_LEFT = 5;
        constexpr int BOTTOM = 6;
        constexpr int BOTTOM_RIGHT = 7;
        constexpr size_t MAX_RULES = 256;

        bool IsSameRuleTile(const TTileCells& tiles, const STileCoord& cell, int ruleTileIndex)
        {
            const auto it = tiles.find(cell);
            return it != tiles.end() && it->second.m_RuleTile == ruleTileIndex;
        }

        nlohmann::json SpriteToJson(const STileSprite& sprite)
        {
            return sprite.m_Transform != 0 ? nlohmann::json{ sprite.m_Tileset, sprite.m_Sprite, sprite.m_Transform }
                                           : nlohmann::json{ sprite.m_Tileset, sprite.m_Sprite };
        }

        STileSprite SpriteFromJson(const nlohmann::json& json)
        {
            STileSprite sprite;
            if (!json.is_array() || (json.size() != 2 && json.size() != 3) ||
                !std::all_of(json.begin(), json.end(),
                             [](const nlohmann::json& element)
                             {
                                 return element.is_number_integer();
                             }))
            {
                return sprite;
            }
            sprite.m_Tileset = std::clamp(json[0].get<int>(), -1, MAX_TILE_INDEX);
            sprite.m_Sprite = std::clamp(json[1].get<int>(), 0, MAX_TILE_INDEX);
            if (json.size() == 3)
            {
                sprite.m_Transform = json[2].get<int>() & TRANSFORM_MASK;
            }
            return sprite;
        }

        STileRule MakeSideRule(bool topEdge, bool bottomEdge, bool leftEdge, bool rightEdge, const STileSprite& sprite)
        {
            const auto side = [](bool isEdge)
            {
                return isEdge ? ETileNeighbor::NOT_SAME : ETileNeighbor::SAME;
            };
            STileRule rule;
            rule.m_aNeighbors[TOP] = side(topEdge);
            rule.m_aNeighbors[BOTTOM] = side(bottomEdge);
            rule.m_aNeighbors[LEFT] = side(leftEdge);
            rule.m_aNeighbors[RIGHT] = side(rightEdge);
            rule.m_Sprite = sprite;
            return rule;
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

    bool CanMakeBlockRules(int topLeftSprite, int sheetColumns, int spriteCount, bool innerCorners)
    {
        const int width = innerCorners ? BLOCK_SIZE + INNER_CORNER_SIZE : BLOCK_SIZE;
        return topLeftSprite >= 0 && sheetColumns >= width && topLeftSprite % sheetColumns + width <= sheetColumns &&
            topLeftSprite + (BLOCK_SIZE - 1) * sheetColumns + width - 1 < spriteCount;
    }

    SRuleTile MakeBlockRuleTile(const std::string& name, int tileset, int topLeftSprite, int sheetColumns,
                                bool innerCorners)
    {
        SRuleTile ruleTile;
        ruleTile.m_Name = name;
        ruleTile.m_Default = { tileset, topLeftSprite + 1 };
        const auto spriteAt = [&](int row, int column)
        {
            return STileSprite{ tileset, topLeftSprite + row * sheetColumns + column };
        };
        const STileSprite center = spriteAt(1, 1);
        for (int row = 0; row < BLOCK_SIZE; ++row)
        {
            for (int column = 0; column < BLOCK_SIZE; ++column)
            {
                if (row == 1 && column == 1)
                {
                    continue;
                }
                ruleTile.m_vRules.push_back(MakeSideRule(row == 0, row == BLOCK_SIZE - 1, column == 0,
                                                         column == BLOCK_SIZE - 1, spriteAt(row, column)));
            }
        }
        if (innerCorners)
        {
            constexpr std::array<int, 4> CORNERS = { BOTTOM_RIGHT, BOTTOM_LEFT, TOP_RIGHT, TOP_LEFT };
            for (int corner = 0; corner < INNER_CORNER_SIZE * INNER_CORNER_SIZE; ++corner)
            {
                STileRule rule =
                    MakeSideRule(false, false, false, false,
                                 spriteAt(corner / INNER_CORNER_SIZE, BLOCK_SIZE + corner % INNER_CORNER_SIZE));
                rule.m_aNeighbors[static_cast<size_t>(CORNERS[static_cast<size_t>(corner)])] = ETileNeighbor::NOT_SAME;
                ruleTile.m_vRules.push_back(rule);
            }
        }
        ruleTile.m_vRules.push_back(MakeSideRule(false, false, false, false, center));
        return ruleTile;
    }

    int FindAnimation(const std::vector<STileAnimation>& vAnimations, const STileSprite& sprite)
    {
        for (size_t i = 0; i < vAnimations.size(); ++i)
        {
            const STileSprite& first = vAnimations[i].m_First;
            if (first.m_Tileset == sprite.m_Tileset && first.m_Sprite == sprite.m_Sprite)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    STileSprite AnimationFrame(const STileAnimation& animation, const STileSprite& sprite, double time)
    {
        const STileAnimation clamped = ClampAnimation(animation);
        const double frames = std::floor(std::max(0.0, time) * clamped.m_FramesPerSecond);
        const int frame = static_cast<int>(std::fmod(frames, static_cast<double>(GetAnimationLength(clamped))));
        STileSprite result = sprite;
        result.m_Sprite = GetAnimationSprite(clamped, frame);
        return result;
    }

    STileAnimation ClampAnimation(const STileAnimation& animation)
    {
        STileAnimation clamped = animation;
        clamped.m_FrameCount = std::clamp(animation.m_FrameCount, 1, MAX_ANIMATION_FRAMES);
        clamped.m_FramesPerSecond = std::isfinite(animation.m_FramesPerSecond)
            ? std::clamp(animation.m_FramesPerSecond, MIN_ANIMATION_FPS, MAX_ANIMATION_FPS)
            : MIN_ANIMATION_FPS;
        clamped.m_First.m_Transform = 0;
        std::erase_if(clamped.m_vFrames,
                      [](int sprite)
                      {
                          return sprite < 0;
                      });
        if (clamped.m_vFrames.size() > static_cast<size_t>(MAX_ANIMATION_FRAMES))
        {
            clamped.m_vFrames.resize(static_cast<size_t>(MAX_ANIMATION_FRAMES));
        }
        return clamped;
    }

    int GetAnimationLength(const STileAnimation& animation)
    {
        return animation.m_vFrames.empty() ? std::max(animation.m_FrameCount, 1)
                                           : static_cast<int>(animation.m_vFrames.size());
    }

    int GetAnimationSprite(const STileAnimation& animation, int frame)
    {
        if (animation.m_vFrames.empty())
        {
            return animation.m_First.m_Sprite + frame;
        }
        const int length = static_cast<int>(animation.m_vFrames.size());
        return animation.m_vFrames[static_cast<size_t>(((frame % length) + length) % length)];
    }

    nlohmann::json ToJson(const STileAnimation& animation)
    {
        nlohmann::json json = { { "first", SpriteToJson(animation.m_First) },
                                { "frames", animation.m_FrameCount },
                                { "fps", animation.m_FramesPerSecond } };
        if (!animation.m_vFrames.empty())
        {
            json["sequence"] = animation.m_vFrames;
        }
        return json;
    }

    STileAnimation AnimationFromJson(const nlohmann::json& json)
    {
        STileAnimation animation;
        if (!json.is_object())
        {
            return animation;
        }
        if (const auto it = json.find("first"); it != json.end())
        {
            animation.m_First = SpriteFromJson(*it);
        }
        if (const auto it = json.find("frames"); it != json.end() && it->is_number_integer())
        {
            animation.m_FrameCount = it->get<int>();
        }
        if (const auto it = json.find("fps"); it != json.end() && it->is_number())
        {
            animation.m_FramesPerSecond = it->get<float>();
        }
        if (const auto it = json.find("sequence"); it != json.end() && it->is_array())
        {
            for (const nlohmann::json& frame : *it)
            {
                if (animation.m_vFrames.size() >= static_cast<size_t>(MAX_ANIMATION_FRAMES))
                {
                    break;
                }
                if (frame.is_number_integer())
                {
                    animation.m_vFrames.push_back(frame.get<int>());
                }
            }
        }
        return ClampAnimation(animation);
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
