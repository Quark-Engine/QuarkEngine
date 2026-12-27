#include "engine/glyph_triangulator.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <limits>
#include <numeric>
#include <utility>

namespace quark
{
    namespace
    {
        constexpr float POINT_EPSILON = 0.001f;
        constexpr float AREA_TOLERANCE = 0.002f;

        using TContour = std::vector<Vec2>;

        struct SEdge
        {
            Vec2 m_Bottom;
            Vec2 m_Top;
            int m_Winding = 0;

            float GetX(float y) const
            {
                const float position = std::clamp((y - m_Bottom.y) / (m_Top.y - m_Bottom.y), 0.0f, 1.0f);
                return m_Bottom.x + (m_Top.x - m_Bottom.x) * position;
            }
        };

        float Cross(const Vec2& origin, const Vec2& first, const Vec2& second)
        {
            return (first.x - origin.x) * (second.y - origin.y) - (first.y - origin.y) * (second.x - origin.x);
        }

        bool IsSamePoint(const Vec2& first, const Vec2& second)
        {
            return std::abs(first.x - second.x) < POINT_EPSILON && std::abs(first.y - second.y) < POINT_EPSILON;
        }

        float SignedArea(const TContour& vPoints)
        {
            float area = 0.0f;
            for (size_t i = 0; i < vPoints.size(); ++i)
            {
                const Vec2& next = vPoints[(i + 1) % vPoints.size()];
                area += vPoints[i].x * next.y - next.x * vPoints[i].y;
            }
            return area * 0.5f;
        }

        bool IsInsideTriangle(const Vec2& point, const Vec2& first, const Vec2& second, const Vec2& third)
        {
            return Cross(first, second, point) >= 0.0f && Cross(second, third, point) >= 0.0f &&
                Cross(third, first, point) >= 0.0f;
        }

        bool IsInsideContour(const Vec2& point, const TContour& vPoints)
        {
            bool isInside = false;
            for (size_t i = 0, previous = vPoints.size() - 1; i < vPoints.size(); previous = i++)
            {
                const Vec2& start = vPoints[i];
                const Vec2& end = vPoints[previous];
                if ((start.y > point.y) != (end.y > point.y) &&
                    point.x < (end.x - start.x) * (point.y - start.y) / (end.y - start.y) + start.x)
                {
                    isInside = !isInside;
                }
            }
            return isInside;
        }

        TContour RemoveDuplicates(const TContour& vContour)
        {
            TContour vPoints;
            for (const Vec2& point : vContour)
            {
                if (vPoints.empty() || !IsSamePoint(vPoints.back(), point))
                {
                    vPoints.push_back(point);
                }
            }
            while (vPoints.size() > 1 && IsSamePoint(vPoints.front(), vPoints.back()))
            {
                vPoints.pop_back();
            }
            return vPoints;
        }

        size_t FindRightmostPoint(const TContour& vPoints)
        {
            const auto it = std::max_element(vPoints.begin(), vPoints.end(),
                                             [](const Vec2& lhs, const Vec2& rhs)
                                             {
                                                 return lhs.x < rhs.x;
                                             });
            return static_cast<size_t>(std::distance(vPoints.begin(), it));
        }

        bool IsInsideCorner(const TContour& vPoints, size_t index, const Vec2& point)
        {
            const Vec2& previous = vPoints[(index + vPoints.size() - 1) % vPoints.size()];
            const Vec2& corner = vPoints[index];
            const Vec2& next = vPoints[(index + 1) % vPoints.size()];
            const bool isLeftOfFirst = Cross(previous, corner, point) >= 0.0f;
            const bool isLeftOfSecond = Cross(corner, next, point) >= 0.0f;
            return Cross(previous, corner, next) >= 0.0f ? isLeftOfFirst && isLeftOfSecond
                                                         : isLeftOfFirst || isLeftOfSecond;
        }

        size_t FindBridgePoint(const TContour& vOuter, const Vec2& holePoint)
        {
            float nearestX = std::numeric_limits<float>::max();
            size_t bridge = vOuter.size();
            for (size_t i = 0; i < vOuter.size(); ++i)
            {
                const size_t next = (i + 1) % vOuter.size();
                const Vec2& start = vOuter[i];
                const Vec2& end = vOuter[next];
                if (start.y > holePoint.y || end.y < holePoint.y || start.y == end.y)
                {
                    continue;
                }
                const float x = start.x + (holePoint.y - start.y) * (end.x - start.x) / (end.y - start.y);
                if (x >= holePoint.x && x < nearestX)
                {
                    nearestX = x;
                    bridge = start.x > end.x ? i : next;
                }
            }
            if (bridge == vOuter.size())
            {
                return bridge;
            }

            const Vec2 hit = { nearestX, holePoint.y };
            const Vec2 corner = vOuter[bridge];
            const bool isAbove = corner.y > holePoint.y;
            float smallestSlope = std::numeric_limits<float>::max();
            for (size_t i = 0; i < vOuter.size(); ++i)
            {
                const Vec2& point = vOuter[i];
                const bool isInside = isAbove ? IsInsideTriangle(point, holePoint, hit, corner)
                                              : IsInsideTriangle(point, holePoint, corner, hit);
                if (!isInside || point.x <= holePoint.x)
                {
                    continue;
                }
                const float slope = std::abs(point.y - holePoint.y) / (point.x - holePoint.x);
                if (slope < smallestSlope)
                {
                    smallestSlope = slope;
                    bridge = i;
                }
            }
            for (size_t i = 0; i < vOuter.size(); ++i)
            {
                if (IsSamePoint(vOuter[i], vOuter[bridge]) && IsInsideCorner(vOuter, i, holePoint))
                {
                    return i;
                }
            }
            return bridge;
        }

        void MergeHole(TContour& vOuter, const TContour& vHole)
        {
            const size_t start = FindRightmostPoint(vHole);
            const size_t bridge = FindBridgePoint(vOuter, vHole[start]);
            if (bridge == vOuter.size())
            {
                return;
            }
            TContour vInserted;
            vInserted.reserve(vHole.size() + 2);
            for (size_t i = 0; i <= vHole.size(); ++i)
            {
                vInserted.push_back(vHole[(start + i) % vHole.size()]);
            }
            vInserted.push_back(vOuter[bridge]);
            vOuter.insert(vOuter.begin() + static_cast<std::ptrdiff_t>(bridge) + 1, vInserted.begin(), vInserted.end());
        }

        bool IsEar(const TContour& vPoints, const std::vector<int>& vIndices, size_t index)
        {
            const size_t count = vIndices.size();
            const Vec2& previous = vPoints[static_cast<size_t>(vIndices[(index + count - 1) % count])];
            const Vec2& current = vPoints[static_cast<size_t>(vIndices[index])];
            const Vec2& next = vPoints[static_cast<size_t>(vIndices[(index + 1) % count])];
            return std::none_of(vIndices.begin(), vIndices.end(),
                                [&](int other)
                                {
                                    const Vec2& point = vPoints[static_cast<size_t>(other)];
                                    return !IsSamePoint(point, previous) && !IsSamePoint(point, current) &&
                                        !IsSamePoint(point, next) && IsInsideTriangle(point, previous, current, next);
                                });
        }

        std::vector<int> Triangulate(const TContour& vPoints)
        {
            std::vector<int> vTriangles;
            std::vector<int> vIndices(vPoints.size());
            std::iota(vIndices.begin(), vIndices.end(), 0);
            size_t index = 0;
            size_t rejected = 0;
            while (vIndices.size() >= 3)
            {
                const size_t count = vIndices.size();
                index %= count;
                const int previous = vIndices[(index + count - 1) % count];
                const int current = vIndices[index];
                const int next = vIndices[(index + 1) % count];
                const float area = Cross(vPoints[static_cast<size_t>(previous)], vPoints[static_cast<size_t>(current)],
                                         vPoints[static_cast<size_t>(next)]);
                const bool isForced = rejected >= count;
                if (area == 0.0f || isForced || (area > 0.0f && IsEar(vPoints, vIndices, index)))
                {
                    if (area > 0.0f)
                    {
                        vTriangles.insert(vTriangles.end(), { previous, current, next });
                    }
                    vIndices.erase(vIndices.begin() + static_cast<std::ptrdiff_t>(index));
                    rejected = 0;
                    continue;
                }
                ++rejected;
                ++index;
            }
            return vTriangles;
        }

        float TrianglesArea(const TContour& vPoints, const std::vector<int>& vTriangles)
        {
            float area = 0.0f;
            for (size_t i = 0; i + 2 < vTriangles.size(); i += 3)
            {
                area +=
                    Cross(vPoints[static_cast<size_t>(vTriangles[i])], vPoints[static_cast<size_t>(vTriangles[i + 1])],
                          vPoints[static_cast<size_t>(vTriangles[i + 2])]);
            }
            return area * 0.5f;
        }

        std::vector<SEdge> CollectEdges(const std::vector<TContour>& vOutlines)
        {
            std::vector<SEdge> vEdges;
            for (const TContour& vOutline : vOutlines)
            {
                for (size_t i = 0; i < vOutline.size(); ++i)
                {
                    const Vec2& start = vOutline[i];
                    const Vec2& end = vOutline[(i + 1) % vOutline.size()];
                    if (start.y < end.y)
                    {
                        vEdges.push_back({ start, end, -1 });
                    }
                    else if (start.y > end.y)
                    {
                        vEdges.push_back({ end, start, 1 });
                    }
                }
            }
            return vEdges;
        }

        std::vector<float> CollectLevels(const std::vector<SEdge>& vEdges)
        {
            std::vector<float> vLevels;
            for (size_t i = 0; i < vEdges.size(); ++i)
            {
                const SEdge& edge = vEdges[i];
                vLevels.insert(vLevels.end(), { edge.m_Bottom.y, edge.m_Top.y });
                for (size_t j = i + 1; j < vEdges.size(); ++j)
                {
                    const SEdge& other = vEdges[j];
                    const float bottom = std::max(edge.m_Bottom.y, other.m_Bottom.y);
                    const float top = std::min(edge.m_Top.y, other.m_Top.y);
                    if (bottom >= top)
                    {
                        continue;
                    }
                    const float bottomGap = edge.GetX(bottom) - other.GetX(bottom);
                    const float topGap = edge.GetX(top) - other.GetX(top);
                    if (bottomGap * topGap < 0.0f)
                    {
                        vLevels.push_back(bottom + (top - bottom) * bottomGap / (bottomGap - topGap));
                    }
                }
            }
            std::sort(vLevels.begin(), vLevels.end());
            vLevels.erase(std::unique(vLevels.begin(), vLevels.end(),
                                      [](float lhs, float rhs)
                                      {
                                          return rhs - lhs < POINT_EPSILON;
                                      }),
                          vLevels.end());
            return vLevels;
        }

        void FillByWinding(SGlyphShape& shape)
        {
            shape.m_vPoints.clear();
            shape.m_vTriangles.clear();
            const std::vector<SEdge> vEdges = CollectEdges(shape.m_vOutlines);
            const std::vector<float> vLevels = CollectLevels(vEdges);
            for (size_t level = 0; level + 1 < vLevels.size(); ++level)
            {
                const float bottom = vLevels[level];
                const float top = vLevels[level + 1];
                const float middle = (bottom + top) * 0.5f;
                std::vector<const SEdge*> vCrossed;
                for (const SEdge& edge : vEdges)
                {
                    if (edge.m_Bottom.y < middle && edge.m_Top.y > middle)
                    {
                        vCrossed.push_back(&edge);
                    }
                }
                std::sort(vCrossed.begin(), vCrossed.end(),
                          [middle](const SEdge* pLhs, const SEdge* pRhs)
                          {
                              return pLhs->GetX(middle) < pRhs->GetX(middle);
                          });
                int winding = 0;
                const SEdge* pStart = nullptr;
                for (const SEdge* pEdge : vCrossed)
                {
                    if (winding == 0)
                    {
                        pStart = pEdge;
                    }
                    winding += pEdge->m_Winding;
                    if (winding == 0)
                    {
                        const int base = static_cast<int>(shape.m_vPoints.size());
                        shape.m_vPoints.insert(shape.m_vPoints.end(),
                                               { { pStart->GetX(bottom), bottom },
                                                 { pEdge->GetX(bottom), bottom },
                                                 { pEdge->GetX(top), top },
                                                 { pStart->GetX(top), top } });
                        shape.m_vTriangles.insert(shape.m_vTriangles.end(),
                                                  { base, base + 1, base + 2, base, base + 2, base + 3 });
                    }
                }
            }
        }

        size_t FindOwner(const std::vector<SGlyphShape>& vShapes, const TContour& vHole)
        {
            size_t owner = vShapes.size();
            float smallestArea = std::numeric_limits<float>::max();
            for (size_t i = 0; i < vShapes.size(); ++i)
            {
                const TContour& vOuter = vShapes[i].m_vOutlines.front();
                const float area = SignedArea(vOuter);
                if (area < smallestArea && IsInsideContour(vHole.front(), vOuter))
                {
                    smallestArea = area;
                    owner = i;
                }
            }
            return owner;
        }
    } // anonymous

    std::vector<SGlyphShape> CGlyphTriangulator::BuildShapes(const std::vector<std::vector<Vec2>>& vContours)
    {
        std::vector<std::pair<TContour, float>> vCleaned;
        float largestArea = 0.0f;
        for (const TContour& vContour : vContours)
        {
            TContour vPoints = RemoveDuplicates(vContour);
            const float area = SignedArea(vPoints);
            if (vPoints.size() < 3 || area == 0.0f)
            {
                continue;
            }
            if (std::abs(area) > std::abs(largestArea))
            {
                largestArea = area;
            }
            vCleaned.emplace_back(std::move(vPoints), area);
        }

        std::vector<SGlyphShape> vShapes;
        std::vector<TContour> vHoles;
        for (auto& [vPoints, area] : vCleaned)
        {
            const bool isHole = (area > 0.0f) != (largestArea > 0.0f);
            if (isHole == (area > 0.0f))
            {
                std::reverse(vPoints.begin(), vPoints.end());
            }
            if (isHole)
            {
                vHoles.push_back(std::move(vPoints));
            }
            else
            {
                vShapes.emplace_back().m_vOutlines.push_back(std::move(vPoints));
            }
        }
        for (TContour& vHole : vHoles)
        {
            const size_t owner = FindOwner(vShapes, vHole);
            if (owner < vShapes.size())
            {
                vShapes[owner].m_vOutlines.push_back(std::move(vHole));
            }
        }

        for (SGlyphShape& shape : vShapes)
        {
            std::sort(shape.m_vOutlines.begin() + 1, shape.m_vOutlines.end(),
                      [](const TContour& lhs, const TContour& rhs)
                      {
                          return lhs[FindRightmostPoint(lhs)].x > rhs[FindRightmostPoint(rhs)].x;
                      });
            shape.m_vPoints = shape.m_vOutlines.front();
            for (size_t i = 1; i < shape.m_vOutlines.size(); ++i)
            {
                MergeHole(shape.m_vPoints, shape.m_vOutlines[i]);
            }
            shape.m_vTriangles = Triangulate(shape.m_vPoints);
            const float expectedArea = std::accumulate(shape.m_vOutlines.begin(), shape.m_vOutlines.end(), 0.0f,
                                                       [](float area, const TContour& vOutline)
                                                       {
                                                           return area + SignedArea(vOutline);
                                                       });
            if (std::abs(TrianglesArea(shape.m_vPoints, shape.m_vTriangles) - expectedArea) >
                std::abs(expectedArea) * AREA_TOLERANCE)
            {
                FillByWinding(shape);
            }
        }
        return vShapes;
    }
} // quark
