#include "engine/glyph_triangulator.h"
#include "test_harness.h"

#include <cmath>
#include <cstddef>
#include <vector>

namespace
{
    std::vector<Vec2> MakeBox(float left, float bottom, float right, float top, bool isClockwise)
    {
        if (isClockwise)
        {
            return { { left, bottom }, { left, top }, { right, top }, { right, bottom }, { left, bottom } };
        }
        return { { left, bottom }, { right, bottom }, { right, top }, { left, top }, { left, bottom } };
    }

    std::vector<Vec2> MakeCircle(float x, float y, float radius, int steps, float direction)
    {
        std::vector<Vec2> vPoints;
        for (int i = 0; i <= steps; ++i)
        {
            const float angle = direction * 6.2831853f * static_cast<float>(i) / static_cast<float>(steps);
            vPoints.push_back({ x + std::cos(angle) * radius, y + std::sin(angle) * radius });
        }
        return vPoints;
    }

    float TriangleArea(const std::vector<quark::SGlyphShape>& vShapes)
    {
        float area = 0.0f;
        for (const quark::SGlyphShape& shape : vShapes)
        {
            for (size_t i = 0; i + 2 < shape.m_vTriangles.size(); i += 3)
            {
                const Vec2& first = shape.m_vPoints[static_cast<size_t>(shape.m_vTriangles[i])];
                const Vec2& second = shape.m_vPoints[static_cast<size_t>(shape.m_vTriangles[i + 1])];
                const Vec2& third = shape.m_vPoints[static_cast<size_t>(shape.m_vTriangles[i + 2])];
                area +=
                    0.5f * ((second.x - first.x) * (third.y - first.y) - (second.y - first.y) * (third.x - first.x));
            }
        }
        return area;
    }

    int Winding(const std::vector<Vec2>& vContour, const Vec2& point)
    {
        int winding = 0;
        for (size_t i = 0; i < vContour.size(); ++i)
        {
            const Vec2& start = vContour[i];
            const Vec2& end = vContour[(i + 1) % vContour.size()];
            if ((start.y <= point.y) != (end.y <= point.y) &&
                start.x + (point.y - start.y) * (end.x - start.x) / (end.y - start.y) > point.x)
            {
                winding += end.y > start.y ? 1 : -1;
            }
        }
        return winding;
    }

    bool IsCovered(const std::vector<quark::SGlyphShape>& vShapes, const Vec2& point)
    {
        for (const quark::SGlyphShape& shape : vShapes)
        {
            for (size_t i = 0; i + 2 < shape.m_vTriangles.size(); i += 3)
            {
                const std::vector<Vec2> vTriangle = { shape.m_vPoints[static_cast<size_t>(shape.m_vTriangles[i])],
                                                      shape.m_vPoints[static_cast<size_t>(shape.m_vTriangles[i + 1])],
                                                      shape.m_vPoints[static_cast<size_t>(shape.m_vTriangles[i + 2])] };
                if (Winding(vTriangle, point) != 0)
                {
                    return true;
                }
            }
        }
        return false;
    }
} // anonymous

TEST(GlyphTriangulator, CutsHolesForBothOrientations)
{
    for (const bool isClockwise : { true, false })
    {
        const std::vector<quark::SGlyphShape> vShapes = quark::CGlyphTriangulator::BuildShapes(
            { MakeBox(0.0f, 0.0f, 10.0f, 10.0f, isClockwise), MakeBox(3.0f, 3.0f, 7.0f, 7.0f, !isClockwise) });
        CHECK(vShapes.size() == 1);
        CHECK(vShapes[0].m_vOutlines.size() == 2);
        CHECK_NEAR(TriangleArea(vShapes), 84.0f, 0.01f);
    }
}

TEST(GlyphTriangulator, KeepsSeparatePartsAndSeveralHoles)
{
    const std::vector<quark::SGlyphShape> vShapes = quark::CGlyphTriangulator::BuildShapes(
        { MakeBox(0.0f, 0.0f, 10.0f, 20.0f, true), MakeBox(2.0f, 2.0f, 8.0f, 8.0f, false),
          MakeBox(2.0f, 12.0f, 8.0f, 18.0f, false), MakeBox(20.0f, 0.0f, 22.0f, 2.0f, true) });
    CHECK(vShapes.size() == 2);
    CHECK_NEAR(TriangleArea(vShapes), 200.0f - 72.0f + 4.0f, 0.01f);
}

TEST(GlyphTriangulator, FillsRoundLettersWithoutOverlaps)
{
    const std::vector<std::vector<Vec2>> vContours = { MakeCircle(0.0f, 0.0f, 50.0f, 64, -1.0f),
                                                       MakeCircle(-5.0f, 20.0f, 15.0f, 48, 1.0f),
                                                       MakeCircle(3.0f, -20.0f, 17.0f, 48, 1.0f) };
    float expected = 0.0f;
    for (const std::vector<Vec2>& vContour : vContours)
    {
        for (size_t i = 0; i + 1 < vContour.size(); ++i)
        {
            expected -= 0.5f * (vContour[i].x * vContour[i + 1].y - vContour[i + 1].x * vContour[i].y);
        }
    }
    CHECK_NEAR(TriangleArea(quark::CGlyphTriangulator::BuildShapes(vContours)), expected, 0.5f);
}

TEST(GlyphTriangulator, FillsSelfOverlappingOutlines)
{
    const std::vector<Vec2> vLoop = { { 0.0f, 0.0f },  { 10.0f, 0.0f }, { 10.0f, 10.0f }, { 4.0f, 10.0f },
                                      { 4.0f, -4.0f }, { 6.0f, -4.0f }, { 6.0f, 8.0f },   { 8.0f, 8.0f },
                                      { 8.0f, 2.0f },  { 0.0f, 2.0f } };
    const std::vector<Vec2> vStar = {
        { 0.0f, 10.0f }, { -5.9f, -8.1f }, { 9.5f, 3.1f }, { -9.5f, 3.1f }, { 5.9f, -8.1f }
    };
    for (const std::vector<Vec2>& vContour : { vLoop, vStar })
    {
        const std::vector<quark::SGlyphShape> vShapes = quark::CGlyphTriangulator::BuildShapes({ vContour });
        int mismatches = 0;
        for (float y = -10.03f; y < 11.0f; y += 0.5f)
        {
            for (float x = -10.02f; x < 11.0f; x += 0.5f)
            {
                mismatches += IsCovered(vShapes, { x, y }) != (Winding(vContour, { x, y }) != 0) ? 1 : 0;
            }
        }
        CHECK(mismatches == 0);
    }
}

TEST(GlyphTriangulator, IgnoresDegenerateContours)
{
    CHECK(quark::CGlyphTriangulator::BuildShapes({}).empty());
    CHECK(
        quark::CGlyphTriangulator::BuildShapes({ {}, { { 1.0f, 1.0f } }, { { 0.0f, 0.0f }, { 1.0f, 0.0f } } }).empty());
}
