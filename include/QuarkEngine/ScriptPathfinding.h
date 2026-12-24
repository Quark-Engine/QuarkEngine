/**
 * @file ScriptPathfinding.h
 * @brief Grid with obstacles and shortest paths for scripts. Included by SDK.h.
 */
#ifndef __QUARKENGINE_SCRIPT_PATHFINDING_H__
#define __QUARKENGINE_SCRIPT_PATHFINDING_H__

#include "QuarkCore/QuarkCore.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <queue>
#include <vector>

namespace quark::script
{
    /** @brief Steps a path may take from one cell to the next. */
    enum class EPathMovement
    {
        FOUR_DIRECTIONS, ///< Left, right, up and down.
        EIGHT_DIRECTIONS ///< Also diagonally. A diagonal step never cuts the corner of an obstacle.
    };

    /**
     * @brief Rectangle of cells that finds the shortest path between two of them.
     *
     * Every cell is walkable or blocked and has a movement cost. Pathfinding::BuildGrid() makes a
     * grid from a Tilemap; fill one by hand for a board game or a generated level.
     *
     * @code
     * CPathGrid grid({ 0, 0 }, { 20, 10 });
     * grid.SetWalkable({ 5, 5 }, false);
     * grid.SetCost({ 6, 5 }, 3.0f);
     * const std::vector<Vec2i> vPath = grid.FindPath({ 0, 5 }, { 19, 5 });
     * @endcode
     */
    class CPathGrid
    {
    public:
        static constexpr int MAX_CELLS = 4000000; ///< Largest number of cells of a grid.

        /** @brief Creates a grid without cells. */
        CPathGrid() = default;

        /**
         * @brief Creates a grid with every cell walkable.
         *
         * @param min Bottom-left cell.
         * @param size Number of cells along X and Y. The grid stays empty when a side is not
         * positive or there are more than MAX_CELLS cells.
         */
        CPathGrid(Vec2i min, Vec2i size)
        {
            if (size.x > 0 && size.y > 0 && static_cast<std::int64_t>(size.x) * size.y <= MAX_CELLS)
            {
                m_Min = min;
                m_Size = size;
                m_vCosts.assign(static_cast<size_t>(size.x) * static_cast<size_t>(size.y), MIN_COST);
            }
        }

        /**
         * @brief Gets the bottom-left cell.
         *
         * @return Cell coordinates.
         */
        Vec2i GetMin() const
        {
            return m_Min;
        }

        /**
         * @brief Gets the number of cells along X and Y.
         *
         * @return Size; (0, 0) for an empty grid.
         */
        Vec2i GetSize() const
        {
            return m_Size;
        }

        /**
         * @brief Checks whether the grid has no cells.
         *
         * @return True for an empty grid.
         */
        bool IsEmpty() const
        {
            return m_vCosts.empty();
        }

        /**
         * @brief Checks whether a cell is inside the grid.
         *
         * @param cell Cell coordinates.
         * @return True when the grid has the cell.
         */
        bool Contains(Vec2i cell) const
        {
            const std::int64_t x = static_cast<std::int64_t>(cell.x) - m_Min.x;
            const std::int64_t y = static_cast<std::int64_t>(cell.y) - m_Min.y;
            return x >= 0 && y >= 0 && x < m_Size.x && y < m_Size.y;
        }

        /**
         * @brief Blocks a cell or makes it walkable again.
         *
         * A cell that becomes walkable has the cost 1.
         *
         * @param cell Cell coordinates. Cells outside the grid are ignored.
         * @param walkable False to block the cell.
         */
        void SetWalkable(Vec2i cell, bool walkable)
        {
            if (Contains(cell) && walkable != IsWalkable(cell))
            {
                m_vCosts[ToIndex(cell)] = walkable ? MIN_COST : BLOCKED;
            }
        }

        /**
         * @brief Checks whether a path may go through a cell.
         *
         * @param cell Cell coordinates.
         * @return True for a walkable cell; false for a blocked one and outside the grid.
         */
        bool IsWalkable(Vec2i cell) const
        {
            return Contains(cell) && m_vCosts[ToIndex(cell)] != BLOCKED;
        }

        /**
         * @brief Makes a cell slower to walk through, for example mud or water.
         *
         * @param cell Cell coordinates. Blocked cells and cells outside the grid are ignored.
         * @param cost Movement cost, 1 for a normal cell. Smaller values are raised to 1.
         */
        void SetCost(Vec2i cell, float cost)
        {
            if (IsWalkable(cell) && std::isfinite(cost))
            {
                m_vCosts[ToIndex(cell)] = std::max(cost, MIN_COST);
            }
        }

        /**
         * @brief Gets the movement cost of a cell.
         *
         * @param cell Cell coordinates.
         * @return Movement cost; 0 for a blocked cell and outside the grid.
         */
        float GetCost(Vec2i cell) const
        {
            return IsWalkable(cell) ? m_vCosts[ToIndex(cell)] : 0.0f;
        }

        /**
         * @brief Finds the walkable cell closest to a cell.
         *
         * Use it when the target of a path can be inside an obstacle.
         *
         * @param cell Cell coordinates; may be blocked or outside the grid.
         * @param maxDistance How far to look, in cells along X and Y.
         * @param outCell Receives the closest walkable cell. Unchanged when there is none.
         * @return True when a walkable cell was found.
         */
        bool FindNearestWalkable(Vec2i cell, int maxDistance, Vec2i& outCell) const
        {
            std::int64_t bestDistance = std::numeric_limits<std::int64_t>::max();
            const std::int64_t range = std::max(maxDistance, 0);
            const std::int64_t minX = std::max<std::int64_t>(cell.x - range, m_Min.x);
            const std::int64_t minY = std::max<std::int64_t>(cell.y - range, m_Min.y);
            const std::int64_t maxX =
                std::min<std::int64_t>(cell.x + range, static_cast<std::int64_t>(m_Min.x) + m_Size.x - 1);
            const std::int64_t maxY =
                std::min<std::int64_t>(cell.y + range, static_cast<std::int64_t>(m_Min.y) + m_Size.y - 1);
            for (std::int64_t y = minY; y <= maxY; ++y)
            {
                for (std::int64_t x = minX; x <= maxX; ++x)
                {
                    const std::int64_t distance = (x - cell.x) * (x - cell.x) + (y - cell.y) * (y - cell.y);
                    const Vec2i candidate{ static_cast<int>(x), static_cast<int>(y) };
                    if (distance < bestDistance && IsWalkable(candidate))
                    {
                        bestDistance = distance;
                        outCell = candidate;
                    }
                }
            }
            return bestDistance != std::numeric_limits<std::int64_t>::max();
        }

        /**
         * @brief Finds the cheapest path between two cells with the A* algorithm.
         *
         * @param from First cell. It may be blocked, so an agent that touches an obstacle can leave it.
         * @param to Last cell.
         * @param movement Steps the path may take.
         * @return Every cell of the path from @p from to @p to, both included. Empty when @p to is
         * blocked, a cell is outside the grid or there is no way between them.
         */
        std::vector<Vec2i> FindPath(Vec2i from, Vec2i to,
                                    EPathMovement movement = EPathMovement::EIGHT_DIRECTIONS) const
        {
            if (!Contains(from) || !IsWalkable(to))
            {
                return {};
            }
            const size_t start = ToIndex(from);
            const size_t goal = ToIndex(to);
            std::vector<float> vDistances(m_vCosts.size(), std::numeric_limits<float>::infinity());
            std::vector<std::int32_t> vParents(m_vCosts.size(), NO_PARENT);
            std::vector<bool> vClosed(m_vCosts.size(), false);
            std::priority_queue<SNode, std::vector<SNode>, SNodeOrder> openNodes;
            vDistances[start] = 0.0f;
            const float startEstimate = Estimate(from, to, movement);
            openNodes.push({ startEstimate, startEstimate, start });
            while (!openNodes.empty())
            {
                const size_t current = openNodes.top().m_Index;
                openNodes.pop();
                if (vClosed[current])
                {
                    continue;
                }
                if (current == goal)
                {
                    return CollectPath(vParents, goal);
                }
                vClosed[current] = true;
                const Vec2i cell = ToCell(current);
                const size_t stepCount = movement == EPathMovement::EIGHT_DIRECTIONS ? A_STEPS.size() : STRAIGHT_STEPS;
                for (size_t i = 0; i < stepCount; ++i)
                {
                    const SStep& step = A_STEPS[i];
                    const Vec2i next{ cell.x + step.m_X, cell.y + step.m_Y };
                    const bool diagonal = i >= STRAIGHT_STEPS;
                    if (!IsWalkable(next) ||
                        (diagonal &&
                         (!IsWalkable({ cell.x + step.m_X, cell.y }) || !IsWalkable({ cell.x, cell.y + step.m_Y }))))
                    {
                        continue;
                    }
                    const size_t index = ToIndex(next);
                    const float distance = vDistances[current] + m_vCosts[index] * (diagonal ? DIAGONAL_LENGTH : 1.0f);
                    if (!vClosed[index] && distance < vDistances[index])
                    {
                        vDistances[index] = distance;
                        vParents[index] = static_cast<std::int32_t>(current);
                        const float estimate = Estimate(next, to, movement);
                        openNodes.push({ distance + estimate, estimate, index });
                    }
                }
            }
            return {};
        }

    private:
        struct SStep
        {
            int m_X = 0;
            int m_Y = 0;
        };

        struct SNode
        {
            float m_Total = 0.0f;
            float m_Estimate = 0.0f;
            size_t m_Index = 0;
        };

        struct SNodeOrder
        {
            bool operator()(const SNode& left, const SNode& right) const
            {
                return left.m_Total != right.m_Total ? left.m_Total > right.m_Total
                                                     : left.m_Estimate > right.m_Estimate;
            }
        };

        static constexpr float BLOCKED = 0.0f;
        static constexpr float MIN_COST = 1.0f;
        static constexpr float DIAGONAL_LENGTH = 1.41421356f;
        static constexpr std::int32_t NO_PARENT = -1;
        static constexpr size_t STRAIGHT_STEPS = 4;
        static constexpr std::array<SStep, 8> A_STEPS = {
            SStep{ 1, 0 }, SStep{ -1, 0 }, SStep{ 0, 1 },  SStep{ 0, -1 },
            SStep{ 1, 1 }, SStep{ -1, 1 }, SStep{ 1, -1 }, SStep{ -1, -1 },
        };

        size_t ToIndex(Vec2i cell) const
        {
            return static_cast<size_t>(cell.y - m_Min.y) * static_cast<size_t>(m_Size.x) +
                static_cast<size_t>(cell.x - m_Min.x);
        }

        Vec2i ToCell(size_t index) const
        {
            const size_t width = static_cast<size_t>(m_Size.x);
            return { m_Min.x + static_cast<int>(index % width), m_Min.y + static_cast<int>(index / width) };
        }

        static float Estimate(Vec2i from, Vec2i to, EPathMovement movement)
        {
            const float x = static_cast<float>(std::abs(to.x - from.x));
            const float y = static_cast<float>(std::abs(to.y - from.y));
            return movement == EPathMovement::EIGHT_DIRECTIONS
                ? std::max(x, y) + (DIAGONAL_LENGTH - 1.0f) * std::min(x, y)
                : x + y;
        }

        std::vector<Vec2i> CollectPath(const std::vector<std::int32_t>& vParents, size_t goal) const
        {
            std::vector<Vec2i> vPath;
            for (std::int32_t index = static_cast<std::int32_t>(goal); index != NO_PARENT;
                 index = vParents[static_cast<size_t>(index)])
            {
                vPath.push_back(ToCell(static_cast<size_t>(index)));
            }
            std::reverse(vPath.begin(), vPath.end());
            return vPath;
        }

        Vec2i m_Min{ 0, 0 };
        Vec2i m_Size{ 0, 0 };
        std::vector<float> m_vCosts;
    };
} // quark::script

#endif // __QUARKENGINE_SCRIPT_PATHFINDING_H__
