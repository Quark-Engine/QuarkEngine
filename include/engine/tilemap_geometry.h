#ifndef __ENGINE_TILEMAP_GEOMETRY_H__
#define __ENGINE_TILEMAP_GEOMETRY_H__

#include "QuarkCore/QuarkCore.hpp"
#include "engine/sprite_geometry.h"

#include <array>
#include <compare>
#include <cstddef>
#include <map>
#include <optional>
#include <vector>

namespace quark
{
    struct STileCoord
    {
        int m_X = 0;
        int m_Y = 0;

        auto operator<=>(const STileCoord& other) const = default;
    };

    struct STileSprite
    {
        int m_Tileset = 0;
        int m_Sprite = 0;
        int m_Transform = 0;

        bool operator==(const STileSprite& other) const = default;
    };

    struct STile
    {
        STileSprite m_Sprite;
        int m_RuleTile = -1;

        bool operator==(const STile& other) const = default;

        bool IsRuleTile() const
        {
            return m_RuleTile >= 0;
        }
        bool IsSameKind(const STile& other) const
        {
            return IsRuleTile() || other.IsRuleTile() ? m_RuleTile == other.m_RuleTile : m_Sprite == other.m_Sprite;
        }
    };

    using TTileCells = std::map<STileCoord, STile>;

    namespace tilemaps
    {
        constexpr int NO_RULE_TILE = -1;
        constexpr float MIN_CELL_SIZE = 0.01f;
        constexpr float MAX_CELL_SIZE = 10000.0f;
        constexpr int MAX_CELL_COORD = 1000000;
        constexpr int MAX_TILE_INDEX = 1000000;
        constexpr int CHUNK_SIZE = 16;
        constexpr int TRANSFORM_FLIP_X = 1;
        constexpr int TRANSFORM_FLIP_Y = 2;
        constexpr int TRANSFORM_ROTATION_SHIFT = 2;
        constexpr int TRANSFORM_ROTATION_MASK = 3 << TRANSFORM_ROTATION_SHIFT;
        constexpr int TRANSFORM_MASK = TRANSFORM_FLIP_X | TRANSFORM_FLIP_Y | TRANSFORM_ROTATION_MASK;

        struct SCellRect
        {
            int m_MinX = 0;
            int m_MinY = 0;
            int m_MaxX = 0;
            int m_MaxY = 0;

            bool operator==(const SCellRect& other) const = default;

            bool Contains(const STileCoord& cell) const
            {
                return cell.m_X >= m_MinX && cell.m_X < m_MaxX && cell.m_Y >= m_MinY && cell.m_Y < m_MaxY;
            }
        };

        Vec2 ClampCellSize(const Vec2& cellSize);
        STileCoord ClampCell(const STileCoord& cell);
        STileCoord ChunkOf(const STileCoord& cell);
        STileCoord CellFromLocal(const Vec2& local, const Vec2& cellSize);
        Vec2 CellMin(const STileCoord& cell, const Vec2& cellSize);
        std::optional<SCellRect> ComputeBounds(const TTileCells& tiles);
        std::vector<SCellRect> MergeCells(const TTileCells& tiles);
        std::vector<STileCoord> LineCells(const STileCoord& from, const STileCoord& to);
        std::vector<STileCoord> FloodFillCells(const TTileCells& tiles, const STileCoord& start,
                                               const SCellRect& bounds, size_t maxCells);
        std::array<Vec3, 4> RectCorners(const SCellRect& rect, const Vec2& cellSize, const Vec2& offset,
                                        const Mat4& world);
        std::optional<Vec2> RayToLocal(const Ray& ray, const Mat4& world, float* pOutDistance = nullptr);
        int GetRotation(int transform);
        int RotateTransform(int transform, int quarterTurns);
        int FlipTransform(int transform, bool flipX);
        void AppendTile(const SSprite& sprite, const STileCoord& cell, const Vec2& cellSize, int transform, Color color,
                        const Mat4& world, std::vector<ColoredVertex3D>& vOutVertices);
    } // tilemaps
} // quark

#endif // __ENGINE_TILEMAP_GEOMETRY_H__
