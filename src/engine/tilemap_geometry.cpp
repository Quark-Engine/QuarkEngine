#include "engine/tilemap_geometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <set>
#include <utility>

namespace quark::tilemaps
{
    namespace
    {
        constexpr float MIN_RAY_DIRECTION = 1e-6f;

        int FloorToCell(float value)
        {
            const float cell = std::floor(value);
            if (!std::isfinite(cell))
            {
                return 0;
            }
            return static_cast<int>(
                std::clamp(cell, static_cast<float>(-MAX_CELL_COORD), static_cast<float>(MAX_CELL_COORD)));
        }
    } // anonymous

    Vec2 ClampCellSize(const Vec2& cellSize)
    {
        const auto clampAxis = [](float value)
        {
            return std::isfinite(value) ? std::clamp(value, MIN_CELL_SIZE, MAX_CELL_SIZE) : 1.0f;
        };
        return { clampAxis(cellSize.x), clampAxis(cellSize.y) };
    }

    STileCoord ChunkOf(const STileCoord& cell)
    {
        const auto floorDivide = [](int value)
        {
            return value >= 0 ? value / CHUNK_SIZE : -((-value + CHUNK_SIZE - 1) / CHUNK_SIZE);
        };
        return { floorDivide(cell.m_X), floorDivide(cell.m_Y) };
    }

    STileCoord ClampCell(const STileCoord& cell)
    {
        return { std::clamp(cell.m_X, -MAX_CELL_COORD, MAX_CELL_COORD),
                 std::clamp(cell.m_Y, -MAX_CELL_COORD, MAX_CELL_COORD) };
    }

    STileCoord CellFromLocal(const Vec2& local, const Vec2& cellSize)
    {
        const Vec2 size = ClampCellSize(cellSize);
        return { FloorToCell(local.x / size.x), FloorToCell(local.y / size.y) };
    }

    Vec2 CellMin(const STileCoord& cell, const Vec2& cellSize)
    {
        const Vec2 size = ClampCellSize(cellSize);
        return { static_cast<float>(cell.m_X) * size.x, static_cast<float>(cell.m_Y) * size.y };
    }

    std::optional<SCellRect> ComputeBounds(const TTileCells& tiles)
    {
        if (tiles.empty())
        {
            return std::nullopt;
        }
        SCellRect bounds = { tiles.begin()->first.m_X, tiles.begin()->first.m_Y, tiles.begin()->first.m_X + 1,
                             tiles.begin()->first.m_Y + 1 };
        for (const auto& [cell, tile] : tiles)
        {
            bounds.m_MinX = std::min(bounds.m_MinX, cell.m_X);
            bounds.m_MinY = std::min(bounds.m_MinY, cell.m_Y);
            bounds.m_MaxX = std::max(bounds.m_MaxX, cell.m_X + 1);
            bounds.m_MaxY = std::max(bounds.m_MaxY, cell.m_Y + 1);
        }
        return bounds;
    }

    std::vector<SCellRect> MergeCells(const TTileCells& tiles)
    {
        std::vector<STileCoord> vCells;
        vCells.reserve(tiles.size());
        for (const auto& [cell, tile] : tiles)
        {
            vCells.push_back(cell);
        }
        std::sort(vCells.begin(), vCells.end(),
                  [](const STileCoord& left, const STileCoord& right)
                  {
                      return std::pair(left.m_Y, left.m_X) < std::pair(right.m_Y, right.m_X);
                  });
        std::vector<SCellRect> vRects;
        std::map<std::pair<int, int>, SCellRect> openRects;
        size_t index = 0;
        while (index < vCells.size())
        {
            const int row = vCells[index].m_Y;
            std::map<std::pair<int, int>, SCellRect> rowRects;
            while (index < vCells.size() && vCells[index].m_Y == row)
            {
                const int start = vCells[index].m_X;
                int end = start + 1;
                ++index;
                while (index < vCells.size() && vCells[index].m_Y == row && vCells[index].m_X == end)
                {
                    ++end;
                    ++index;
                }
                const std::pair<int, int> key = { start, end };
                const auto it = openRects.find(key);
                if (it != openRects.end() && it->second.m_MaxY == row)
                {
                    SCellRect rect = it->second;
                    rect.m_MaxY = row + 1;
                    rowRects.emplace(key, rect);
                    openRects.erase(it);
                }
                else
                {
                    rowRects.emplace(key, SCellRect{ start, row, end, row + 1 });
                }
            }
            for (const auto& [key, rect] : openRects)
            {
                vRects.push_back(rect);
            }
            openRects = std::move(rowRects);
        }
        for (const auto& [key, rect] : openRects)
        {
            vRects.push_back(rect);
        }
        std::sort(vRects.begin(), vRects.end(),
                  [](const SCellRect& left, const SCellRect& right)
                  {
                      return std::pair(left.m_MinY, left.m_MinX) < std::pair(right.m_MinY, right.m_MinX);
                  });
        return vRects;
    }

    std::vector<STileCoord> LineCells(const STileCoord& from, const STileCoord& to)
    {
        std::vector<STileCoord> vCells;
        const int deltaX = std::abs(to.m_X - from.m_X);
        const int deltaY = -std::abs(to.m_Y - from.m_Y);
        const int stepX = from.m_X < to.m_X ? 1 : -1;
        const int stepY = from.m_Y < to.m_Y ? 1 : -1;
        int error = deltaX + deltaY;
        STileCoord cell = from;
        while (true)
        {
            vCells.push_back(cell);
            if (cell == to)
            {
                return vCells;
            }
            const int doubled = error * 2;
            if (doubled >= deltaY)
            {
                error += deltaY;
                cell.m_X += stepX;
            }
            if (doubled <= deltaX)
            {
                error += deltaX;
                cell.m_Y += stepY;
            }
        }
    }

    std::vector<STileCoord> FloodFillCells(const TTileCells& tiles, const STileCoord& start, const SCellRect& bounds,
                                           size_t maxCells)
    {
        constexpr std::array<STileCoord, 4> FILL_STEPS = { STileCoord{ 1, 0 }, STileCoord{ -1, 0 }, STileCoord{ 0, 1 },
                                                           STileCoord{ 0, -1 } };
        if (!bounds.Contains(start))
        {
            return {};
        }
        const auto startIt = tiles.find(start);
        const auto matches = [&tiles, &startIt](const STileCoord& cell)
        {
            const auto it = tiles.find(cell);
            if (startIt == tiles.end() || it == tiles.end())
            {
                return startIt == tiles.end() && it == tiles.end();
            }
            return it->second.IsSameKind(startIt->second);
        };
        std::vector<STileCoord> vCells;
        std::vector<STileCoord> vPending = { start };
        std::set<STileCoord> visited = { start };
        while (!vPending.empty())
        {
            const STileCoord cell = vPending.back();
            vPending.pop_back();
            vCells.push_back(cell);
            if (vCells.size() > maxCells)
            {
                return {};
            }
            for (const STileCoord& step : FILL_STEPS)
            {
                const STileCoord next = { cell.m_X + step.m_X, cell.m_Y + step.m_Y };
                if (bounds.Contains(next) && matches(next) && visited.insert(next).second)
                {
                    vPending.push_back(next);
                }
            }
        }
        std::sort(vCells.begin(), vCells.end());
        return vCells;
    }

    std::array<Vec3, 4> RectCorners(const SCellRect& rect, const Vec2& cellSize, const Vec2& offset, const Mat4& world)
    {
        const Vec2 low = CellMin({ rect.m_MinX, rect.m_MinY }, cellSize) + offset;
        const Vec2 high = CellMin({ rect.m_MaxX, rect.m_MaxY }, cellSize) + offset;
        return { Vec3(world * Vec3{ low.x, low.y, 0.0f }), Vec3(world * Vec3{ high.x, low.y, 0.0f }),
                 Vec3(world * Vec3{ high.x, high.y, 0.0f }), Vec3(world * Vec3{ low.x, high.y, 0.0f }) };
    }

    std::optional<Vec2> RayToLocal(const Ray& ray, const Mat4& world, float* pOutDistance)
    {
        const Mat4 inverse = MatrixInvert(world);
        const Vec3 origin = Vec3(inverse * ray.position);
        const Vec3 target = Vec3(inverse * (ray.position + ray.direction));
        const Vec3 direction = target - origin;
        if (std::fabs(direction.z) < MIN_RAY_DIRECTION)
        {
            return std::nullopt;
        }
        const float fraction = -origin.z / direction.z;
        if (fraction < 0.0f || !std::isfinite(fraction))
        {
            return std::nullopt;
        }
        const Vec3 local = origin + direction * fraction;
        if (pOutDistance)
        {
            *pOutDistance = (Vec3(world * local) - ray.position).length();
        }
        return Vec2{ local.x, local.y };
    }

    int GetRotation(int transform)
    {
        return (transform & TRANSFORM_ROTATION_MASK) >> TRANSFORM_ROTATION_SHIFT;
    }

    int RotateTransform(int transform, int quarterTurns)
    {
        const int rotation = ((GetRotation(transform) + quarterTurns) % 4 + 4) % 4;
        return (transform & ~TRANSFORM_ROTATION_MASK) | rotation << TRANSFORM_ROTATION_SHIFT;
    }

    int FlipTransform(int transform, bool flipX)
    {
        const bool sideways = GetRotation(transform) % 2 != 0;
        return transform ^ (flipX != sideways ? TRANSFORM_FLIP_X : TRANSFORM_FLIP_Y);
    }

    void AppendTile(const SSprite& sprite, const STileCoord& cell, const Vec2& cellSize, int transform, Color color,
                    const Mat4& world, std::vector<ColoredVertex3D>& vOutVertices)
    {
        const SCellRect rect = { cell.m_X, cell.m_Y, cell.m_X + 1, cell.m_Y + 1 };
        const std::array<Vec3, 4> aCorners = RectCorners(rect, cellSize, { 0.0f, 0.0f }, world);
        const int rotation = GetRotation(transform);
        std::array<Vec3, 4> aRotated;
        for (size_t corner = 0; corner < aRotated.size(); ++corner)
        {
            aRotated[corner] = aCorners[(corner + static_cast<size_t>(rotation)) % aCorners.size()];
        }
        sprites::AppendQuad(sprite, aRotated, (transform & TRANSFORM_FLIP_X) != 0, (transform & TRANSFORM_FLIP_Y) != 0,
                            color, vOutVertices);
    }
} // quark::tilemaps
