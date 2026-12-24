#include "test_harness.h"

#include "QuarkEngine/ScriptPathfinding.h"

#include <cmath>
#include <cstdlib>
#include <limits>
#include <random>
#include <vector>

namespace
{
    using quark::script::CPathGrid;
    using quark::script::EPathMovement;

    float PathCost(const CPathGrid& grid, const std::vector<Vec2i>& vPath)
    {
        float cost = 0.0f;
        for (size_t i = 1; i < vPath.size(); ++i)
        {
            const bool diagonal = vPath[i].x != vPath[i - 1].x && vPath[i].y != vPath[i - 1].y;
            cost += grid.GetCost(vPath[i]) * (diagonal ? std::sqrt(2.0f) : 1.0f);
        }
        return cost;
    }

    bool IsValidPath(const CPathGrid& grid, const std::vector<Vec2i>& vPath)
    {
        for (size_t i = 1; i < vPath.size(); ++i)
        {
            const Vec2i step{ vPath[i].x - vPath[i - 1].x, vPath[i].y - vPath[i - 1].y };
            if (!grid.IsWalkable(vPath[i]) || std::abs(step.x) > 1 || std::abs(step.y) > 1 ||
                !grid.IsWalkable({ vPath[i - 1].x + step.x, vPath[i - 1].y }) ||
                !grid.IsWalkable({ vPath[i - 1].x, vPath[i - 1].y + step.y }))
            {
                return false;
            }
        }
        return true;
    }

    float ExhaustiveDistance(const CPathGrid& grid, Vec2i from, Vec2i to, bool diagonals)
    {
        const Vec2i size = grid.GetSize();
        std::vector<float> vDistances(static_cast<size_t>(size.x * size.y), std::numeric_limits<float>::infinity());
        const auto index = [size](int x, int y)
        {
            return static_cast<size_t>(y * size.x + x);
        };
        vDistances[index(from.x, from.y)] = 0.0f;
        for (bool changed = true; changed;)
        {
            changed = false;
            for (int y = 0; y < size.y; ++y)
            {
                for (int x = 0; x < size.x; ++x)
                {
                    for (int dy = -1; dy <= 1; ++dy)
                    {
                        for (int dx = -1; dx <= 1; ++dx)
                        {
                            const bool diagonal = dx != 0 && dy != 0;
                            if ((dx == 0 && dy == 0) || (diagonal && !diagonals) ||
                                !grid.IsWalkable({ x + dx, y + dy }) ||
                                (diagonal && (!grid.IsWalkable({ x + dx, y }) || !grid.IsWalkable({ x, y + dy }))))
                            {
                                continue;
                            }
                            const float distance = vDistances[index(x, y)] +
                                grid.GetCost({ x + dx, y + dy }) * (diagonal ? std::sqrt(2.0f) : 1.0f);
                            if (distance < vDistances[index(x + dx, y + dy)] - 0.0001f)
                            {
                                vDistances[index(x + dx, y + dy)] = distance;
                                changed = true;
                            }
                        }
                    }
                }
            }
        }
        return vDistances[index(to.x, to.y)];
    }
} // anonymous

TEST(Pathfinding, GoesStraightWithoutObstacles)
{
    const CPathGrid grid({ -5, -5 }, { 10, 10 });
    const std::vector<Vec2i> vPath = grid.FindPath({ -5, -5 }, { 4, -5 });
    CHECK(vPath.size() == 10);
    CHECK(vPath.front() == (Vec2i{ -5, -5 }));
    CHECK(vPath.back() == (Vec2i{ 4, -5 }));
    CHECK(grid.FindPath({ 0, 0 }, { 3, 3 }).size() == 4);
    CHECK(grid.FindPath({ 0, 0 }, { 3, 3 }, EPathMovement::FOUR_DIRECTIONS).size() == 7);
    CHECK(grid.FindPath({ 2, 2 }, { 2, 2 }).size() == 1);
}

TEST(Pathfinding, DoesNotCutCornersOfObstacles)
{
    CPathGrid grid({ 0, 0 }, { 2, 2 });
    grid.SetWalkable({ 1, 0 }, false);
    CHECK(grid.FindPath({ 0, 0 }, { 1, 1 }).size() == 3);
    grid.SetWalkable({ 0, 1 }, false);
    CHECK(grid.FindPath({ 0, 0 }, { 1, 1 }).empty());
}

TEST(Pathfinding, ReturnsNothingWithoutAWay)
{
    CPathGrid grid({ 0, 0 }, { 5, 5 });
    for (int y = 0; y < 5; ++y)
    {
        grid.SetWalkable({ 2, y }, false);
    }
    CHECK(grid.FindPath({ 0, 0 }, { 4, 0 }).empty());
    CHECK(grid.FindPath({ 0, 0 }, { 2, 0 }).empty());
    CHECK(grid.FindPath({ 0, 0 }, { 9, 0 }).empty());
    CHECK(grid.FindPath({ -1, 0 }, { 1, 0 }).empty());
    CHECK(grid.FindPath({ 2, 2 }, { 4, 2 }).size() == 3);
    CHECK(CPathGrid().FindPath({ 0, 0 }, { 0, 0 }).empty());
}

TEST(Pathfinding, PrefersCheapCells)
{
    CPathGrid grid({ 0, 0 }, { 5, 3 });
    grid.SetCost({ 2, 1 }, 10.0f);
    const std::vector<Vec2i> vPath = grid.FindPath({ 0, 1 }, { 4, 1 });
    CHECK(IsValidPath(grid, vPath));
    for (const Vec2i& cell : vPath)
    {
        CHECK(cell != (Vec2i{ 2, 1 }));
    }
    grid.SetCost({ 2, 1 }, 0.1f);
    CHECK_NEAR(grid.GetCost({ 2, 1 }), 1.0f, 1e-5f);
}

TEST(Pathfinding, FindsTheCheapestPathOnRandomGrids)
{
    std::mt19937 random(7);
    for (int round = 0; round < 60; ++round)
    {
        CPathGrid grid({ 0, 0 }, { 14, 11 });
        for (int y = 0; y < 11; ++y)
        {
            for (int x = 0; x < 14; ++x)
            {
                grid.SetWalkable({ x, y }, random() % 100 >= 28);
                grid.SetCost({ x, y }, random() % 4 == 0 ? 3.0f : 1.0f);
            }
        }
        grid.SetWalkable({ 0, 0 }, true);
        grid.SetWalkable({ 13, 10 }, true);
        for (const bool diagonals : { false, true })
        {
            const std::vector<Vec2i> vPath = grid.FindPath(
                { 0, 0 }, { 13, 10 }, diagonals ? EPathMovement::EIGHT_DIRECTIONS : EPathMovement::FOUR_DIRECTIONS);
            const float expected = ExhaustiveDistance(grid, { 0, 0 }, { 13, 10 }, diagonals);
            CHECK(vPath.empty() == !std::isfinite(expected));
            if (!vPath.empty())
            {
                CHECK(IsValidPath(grid, vPath));
                CHECK_NEAR(PathCost(grid, vPath), expected, 0.01f);
            }
        }
    }
}

TEST(Pathfinding, FindsTheNearestWalkableCell)
{
    CPathGrid grid({ 0, 0 }, { 5, 5 });
    grid.SetWalkable({ 2, 2 }, false);
    grid.SetWalkable({ 1, 2 }, false);
    grid.SetWalkable({ 2, 1 }, false);
    grid.SetWalkable({ 2, 3 }, false);
    Vec2i cell{ 0, 0 };
    CHECK(grid.FindNearestWalkable({ 2, 2 }, 2, cell));
    CHECK(cell == (Vec2i{ 3, 2 }));
    CHECK(!grid.FindNearestWalkable({ 2, 2 }, 0, cell));
    CHECK(grid.FindNearestWalkable({ -3, 4 }, 3, cell));
    CHECK(cell == (Vec2i{ 0, 4 }));
}

TEST(Pathfinding, RejectsHugeGrids)
{
    CHECK(CPathGrid({ 0, 0 }, { 100000, 100000 }).IsEmpty());
    CHECK(CPathGrid({ 0, 0 }, { 0, 5 }).IsEmpty());
}
