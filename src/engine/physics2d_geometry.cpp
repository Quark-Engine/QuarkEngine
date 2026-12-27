#include "engine/physics2d_geometry.h"

#include "component.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <utility>
#include <vector>

namespace quark::physics2d
{
    namespace
    {
        constexpr float MIN_AREA = 1e-10f;
        constexpr float EDGE_PREFERENCE = 0.0005f;

        float Length(const Vec2& vector)
        {
            return std::sqrt(Dot(vector, vector));
        }

        Vec2 EdgeNormal(const Vec2& start, const Vec2& end)
        {
            const Vec2 edge = end - start;
            const float length = Length(edge);
            return length > 0.0f ? Vec2{ edge.y / length, -edge.x / length } : Vec2{ 0.0f, 0.0f };
        }

        Vec2 EdgeNormal(const SShape& shape, int edge)
        {
            return EdgeNormal(shape.m_aPoints[static_cast<size_t>(edge)],
                              shape.m_aPoints[static_cast<size_t>((edge + 1) % shape.m_PointCount)]);
        }

        std::pair<int, float> FindMaxSeparation(const SShape& reference, const SShape& other)
        {
            int bestEdge = 0;
            float bestSeparation = -FLT_MAX;
            for (int edge = 0; edge < reference.m_PointCount; ++edge)
            {
                const Vec2 normal = EdgeNormal(reference, edge);
                float separation = FLT_MAX;
                for (int point = 0; point < other.m_PointCount; ++point)
                {
                    separation = std::min(separation,
                                          Dot(normal,
                                              other.m_aPoints[static_cast<size_t>(point)] -
                                                  reference.m_aPoints[static_cast<size_t>(edge)]));
                }
                if (separation > bestSeparation)
                {
                    bestSeparation = separation;
                    bestEdge = edge;
                }
            }
            return { bestEdge, bestSeparation };
        }

        void AddPoint(SManifold& manifold, const Vec2& point, float separation, std::uint32_t id)
        {
            manifold.m_aPoints[static_cast<size_t>(manifold.m_PointCount++)] = { point, separation, id };
        }

        SManifold CollideCircles(const SShape& first, const SShape& second, float margin)
        {
            SManifold manifold;
            const Vec2 delta = second.m_aPoints[0] - first.m_aPoints[0];
            const float distance = Length(delta);
            const float separation = distance - first.m_Radius - second.m_Radius;
            if (separation > margin)
            {
                return manifold;
            }
            manifold.m_Normal = distance > 1e-6f ? delta * (1.0f / distance) : Vec2{ 0.0f, 1.0f };
            AddPoint(manifold, first.m_aPoints[0] + manifold.m_Normal * (first.m_Radius + separation * 0.5f),
                     separation, 0);
            return manifold;
        }

        SManifold CollidePolygonAndCircle(const SShape& polygon, const SShape& circle, float margin)
        {
            SManifold manifold;
            const Vec2 center = circle.m_aPoints[0];
            const auto [edge, separation] = FindMaxSeparation(polygon, circle);
            if (separation - circle.m_Radius > margin)
            {
                return manifold;
            }
            const Vec2 start = polygon.m_aPoints[static_cast<size_t>(edge)];
            const Vec2 end = polygon.m_aPoints[static_cast<size_t>((edge + 1) % polygon.m_PointCount)];
            const float beforeStart = Dot(center - start, end - start);
            const float afterEnd = Dot(center - end, start - end);
            if (separation > 0.0f && (beforeStart < 0.0f || afterEnd < 0.0f))
            {
                const Vec2 corner = beforeStart < 0.0f ? start : end;
                const Vec2 delta = center - corner;
                const float distance = Length(delta);
                if (distance - circle.m_Radius > margin || distance <= 0.0f)
                {
                    return manifold;
                }
                manifold.m_Normal = delta * (1.0f / distance);
                AddPoint(manifold, corner + manifold.m_Normal * ((distance - circle.m_Radius) * 0.5f),
                         distance - circle.m_Radius, 0);
                return manifold;
            }
            manifold.m_Normal = EdgeNormal(polygon, edge);
            AddPoint(manifold, center - manifold.m_Normal * ((separation + circle.m_Radius) * 0.5f),
                     separation - circle.m_Radius, 0);
            return manifold;
        }

        SManifold CollidePolygons(const SShape& first, const SShape& second, float margin)
        {
            SManifold manifold;
            const auto [firstEdge, firstSeparation] = FindMaxSeparation(first, second);
            const auto [secondEdge, secondSeparation] = FindMaxSeparation(second, first);
            if (firstSeparation > margin || secondSeparation > margin)
            {
                return manifold;
            }
            const bool flipped = secondSeparation > firstSeparation + EDGE_PREFERENCE;
            const SShape& reference = flipped ? second : first;
            const SShape& incident = flipped ? first : second;
            const int referenceEdge = flipped ? secondEdge : firstEdge;
            const Vec2 normal = EdgeNormal(reference, referenceEdge);

            int incidentEdge = 0;
            float bestAlignment = FLT_MAX;
            for (int edge = 0; edge < incident.m_PointCount; ++edge)
            {
                const float alignment = Dot(normal, EdgeNormal(incident, edge));
                if (alignment < bestAlignment)
                {
                    bestAlignment = alignment;
                    incidentEdge = edge;
                }
            }

            const Vec2 start = reference.m_aPoints[static_cast<size_t>(referenceEdge)];
            const Vec2 end = reference.m_aPoints[static_cast<size_t>((referenceEdge + 1) % reference.m_PointCount)];
            const float edgeLength = Length(end - start);
            const Vec2 tangent = (end - start) * (1.0f / std::max(edgeLength, 1e-12f));
            const Vec2 incidentStart = incident.m_aPoints[static_cast<size_t>(incidentEdge)];
            const Vec2 incidentEnd =
                incident.m_aPoints[static_cast<size_t>((incidentEdge + 1) % incident.m_PointCount)];
            const float alongStart = Dot(incidentStart - start, tangent);
            const float alongEnd = Dot(incidentEnd - start, tangent);
            if (std::max(alongStart, alongEnd) < 0.0f || std::min(alongStart, alongEnd) > edgeLength)
            {
                return manifold;
            }

            const auto clip = [&](const Vec2& from, float alongFrom, float alongTo, const Vec2& to)
            {
                const float clamped = std::clamp(alongFrom, 0.0f, edgeLength);
                const float range = alongTo - alongFrom;
                return std::fabs(range) > 1e-12f ? from + (to - from) * ((clamped - alongFrom) / range) : from;
            };
            const std::array<Vec2, 2> aClipped = { clip(incidentStart, alongStart, alongEnd, incidentEnd),
                                                   clip(incidentEnd, alongEnd, alongStart, incidentStart) };
            manifold.m_Normal = flipped ? normal * -1.0f : normal;
            for (std::uint32_t index = 0; index < 2; ++index)
            {
                const float separation = Dot(aClipped[index] - start, normal);
                if (separation <= margin)
                {
                    const std::uint32_t id = (flipped ? 1u : 0u) << 24 |
                        static_cast<std::uint32_t>(referenceEdge) << 16 |
                        static_cast<std::uint32_t>(incidentEdge) << 8 | index;
                    AddPoint(manifold, aClipped[index] - normal * (separation * 0.5f), separation, id);
                }
            }
            return manifold;
        }

        std::vector<Vec2> BuildHull(std::vector<Vec2> vPoints)
        {
            std::sort(vPoints.begin(), vPoints.end(),
                      [](const Vec2& first, const Vec2& second)
                      {
                          return first.x < second.x || (first.x == second.x && first.y < second.y);
                      });
            std::vector<Vec2> vHull;
            const auto addChain = [&vHull](auto begin, auto end)
            {
                const size_t chainStart = vHull.size();
                for (auto it = begin; it != end; ++it)
                {
                    while (vHull.size() >= chainStart + 2 &&
                           Cross(vHull.back() - vHull[vHull.size() - 2], *it - vHull.back()) <= 1e-12f)
                    {
                        vHull.pop_back();
                    }
                    vHull.push_back(*it);
                }
                vHull.pop_back();
            };
            if (vPoints.size() < 2)
            {
                return vPoints;
            }
            addChain(vPoints.begin(), vPoints.end());
            addChain(vPoints.rbegin(), vPoints.rend());
            return vHull;
        }

        bool IsOriginInside(const std::vector<Vec2>& vHull, float radius)
        {
            bool inside = vHull.size() >= 3;
            for (size_t i = 0; i < vHull.size(); ++i)
            {
                const Vec2& start = vHull[i];
                const Vec2 edge = vHull[(i + 1) % vHull.size()] - start;
                inside = inside && Cross(edge, start * -1.0f) >= 0.0f;
                const float lengthSquared = Dot(edge, edge);
                const float along =
                    lengthSquared > 0.0f ? std::clamp(Dot(start * -1.0f, edge) / lengthSquared, 0.0f, 1.0f) : 0.0f;
                if (Length(start + edge * along) <= radius)
                {
                    return true;
                }
            }
            return inside;
        }
    } // anonymous

    Vec2 Rotate(const Vec2& vector, float angle)
    {
        const float sine = std::sin(angle);
        const float cosine = std::cos(angle);
        return { cosine * vector.x - sine * vector.y, sine * vector.x + cosine * vector.y };
    }

    SShape MakeCircle(const Vec2& center, float radius)
    {
        SShape shape;
        shape.m_aPoints[0] = center;
        shape.m_PointCount = 1;
        shape.m_Radius = radius;
        return shape;
    }

    SShape MakeBox(const Vec2& center, const Vec2& size, float angle)
    {
        const Vec2 half = { std::fabs(size.x) * 0.5f, std::fabs(size.y) * 0.5f };
        SShape shape;
        shape.m_aPoints = { center + Rotate({ -half.x, -half.y }, angle), center + Rotate({ half.x, -half.y }, angle),
                            center + Rotate({ half.x, half.y }, angle), center + Rotate({ -half.x, half.y }, angle) };
        shape.m_PointCount = 4;
        return shape;
    }

    SShape MakeShape(const CCollider2DComponent& collider, const Mat4& world)
    {
        const auto transformPoint = [&world](const Vec2& point)
        {
            const Vec3 transformed = Vec3(world * Vec3{ point.x, point.y, 0.0f });
            return Vec2{ transformed.x, transformed.y };
        };
        if (collider.GetType() == COMPONENT_TILEMAP_COLLIDER_2D)
        {
            return {};
        }
        if (collider.GetType() == COMPONENT_CIRCLE_COLLIDER_2D)
        {
            const float scale = std::max(std::hypot(world.m[0], world.m[1]), std::hypot(world.m[4], world.m[5]));
            const float radius = static_cast<const CCircleCollider2DComponent&>(collider).m_Radius * scale;
            return radius > 0.0f ? MakeCircle(transformPoint(collider.m_Offset), radius) : SShape{};
        }
        const Vec2 size = static_cast<const CBoxCollider2DComponent&>(collider).m_Size;
        const SShape box = MakeBox(collider.m_Offset, size, 0.0f);
        std::array<Vec3, 4> aCorners = {};
        for (size_t i = 0; i < aCorners.size(); ++i)
        {
            const Vec2 point = transformPoint(box.m_aPoints[i]);
            aCorners[i] = { point.x, point.y, 0.0f };
        }
        return MakeWorldQuad(aCorners);
    }

    SShape MakeWorldQuad(const std::array<Vec3, 4>& aCorners)
    {
        SShape shape;
        shape.m_PointCount = 4;
        for (size_t i = 0; i < aCorners.size(); ++i)
        {
            shape.m_aPoints[i] = { aCorners[i].x, aCorners[i].y };
        }
        const float area = Cross(shape.m_aPoints[1] - shape.m_aPoints[0], shape.m_aPoints[3] - shape.m_aPoints[0]);
        if (std::fabs(area) < MIN_AREA || !std::isfinite(area))
        {
            return {};
        }
        if (area < 0.0f)
        {
            std::swap(shape.m_aPoints[1], shape.m_aPoints[3]);
        }
        return shape;
    }

    SShape MoveShape(const SShape& shape, const Vec2& pivot, const Vec2& translation, float angle)
    {
        SShape moved = shape;
        for (int i = 0; i < shape.m_PointCount; ++i)
        {
            Vec2& point = moved.m_aPoints[static_cast<size_t>(i)];
            point = pivot + Rotate(point - pivot, angle) + translation;
        }
        return moved;
    }

    SBounds ComputeBounds(const SShape& shape)
    {
        SBounds bounds = { shape.m_aPoints[0], shape.m_aPoints[0] };
        for (int i = 1; i < shape.m_PointCount; ++i)
        {
            const Vec2& point = shape.m_aPoints[static_cast<size_t>(i)];
            bounds.m_Min = { std::min(bounds.m_Min.x, point.x), std::min(bounds.m_Min.y, point.y) };
            bounds.m_Max = { std::max(bounds.m_Max.x, point.x), std::max(bounds.m_Max.y, point.y) };
        }
        const Vec2 radius = { shape.m_Radius, shape.m_Radius };
        return { bounds.m_Min - radius, bounds.m_Max + radius };
    }

    SBounds MergeBounds(const SBounds& first, const SBounds& second)
    {
        return { { std::min(first.m_Min.x, second.m_Min.x), std::min(first.m_Min.y, second.m_Min.y) },
                 { std::max(first.m_Max.x, second.m_Max.x), std::max(first.m_Max.y, second.m_Max.y) } };
    }

    SBounds SweepBounds(const SBounds& bounds, const Vec2& translation, float margin)
    {
        const Vec2 extent = { margin, margin };
        const SBounds swept = MergeBounds(bounds, { bounds.m_Min + translation, bounds.m_Max + translation });
        return { swept.m_Min - extent, swept.m_Max + extent };
    }

    bool BoundsOverlap(const SBounds& first, const SBounds& second)
    {
        return first.m_Min.x <= second.m_Max.x && second.m_Min.x <= first.m_Max.x && first.m_Min.y <= second.m_Max.y &&
            second.m_Min.y <= first.m_Max.y;
    }

    SMassData ComputeMass(const SShape& shape)
    {
        SMassData mass;
        if (shape.m_PointCount == 1)
        {
            const float radiusSquared = shape.m_Radius * shape.m_Radius;
            mass.m_Area = PI * radiusSquared;
            mass.m_Inertia = mass.m_Area * radiusSquared * 0.5f;
            mass.m_Center = shape.m_aPoints[0];
            return mass;
        }
        const Vec2 origin = shape.m_aPoints[0];
        Vec2 center = { 0.0f, 0.0f };
        float inertia = 0.0f;
        for (int i = 1; i + 1 < shape.m_PointCount; ++i)
        {
            const Vec2 first = shape.m_aPoints[static_cast<size_t>(i)] - origin;
            const Vec2 second = shape.m_aPoints[static_cast<size_t>(i + 1)] - origin;
            const float area = Cross(first, second) * 0.5f;
            mass.m_Area += area;
            center = center + (first + second) * (area / 3.0f);
            inertia += area / 6.0f * (Dot(first, first) + Dot(first, second) + Dot(second, second));
        }
        if (mass.m_Area > 0.0f)
        {
            center = center * (1.0f / mass.m_Area);
            mass.m_Center = origin + center;
            mass.m_Inertia = std::max(0.0f, inertia - mass.m_Area * Dot(center, center));
        }
        return mass;
    }

    SManifold Collide(const SShape& first, const SShape& second, float margin)
    {
        if (first.m_PointCount == 0 || second.m_PointCount == 0)
        {
            return {};
        }
        if (first.m_PointCount == 1 && second.m_PointCount == 1)
        {
            return CollideCircles(first, second, margin);
        }
        if (second.m_PointCount == 1)
        {
            return CollidePolygonAndCircle(first, second, margin);
        }
        if (first.m_PointCount == 1)
        {
            SManifold manifold = CollidePolygonAndCircle(second, first, margin);
            manifold.m_Normal = manifold.m_Normal * -1.0f;
            return manifold;
        }
        return CollidePolygons(first, second, margin);
    }

    bool Overlaps(const SShape& first, const SShape& second)
    {
        return CastShape(first, { 0.0f, 0.0f }, second).m_StartsInside;
    }

    SShapeCast CastShape(const SShape& moving, const Vec2& translation, const SShape& target)
    {
        SShapeCast cast;
        if (moving.m_PointCount == 0 || target.m_PointCount == 0)
        {
            return cast;
        }
        std::vector<Vec2> vDifferences;
        for (int i = 0; i < target.m_PointCount; ++i)
        {
            for (int j = 0; j < moving.m_PointCount; ++j)
            {
                vDifferences.push_back(target.m_aPoints[static_cast<size_t>(i)] -
                                       moving.m_aPoints[static_cast<size_t>(j)]);
            }
        }
        const std::vector<Vec2> vHull = BuildHull(std::move(vDifferences));
        const float radius = moving.m_Radius + target.m_Radius;
        const float length = Length(translation);
        if (IsOriginInside(vHull, radius))
        {
            cast.m_Hit = true;
            cast.m_StartsInside = true;
            cast.m_Fraction = 0.0f;
            cast.m_Normal = length > 0.0f ? translation * (-1.0f / length) : Vec2{ 0.0f, 0.0f };
            return cast;
        }
        if (length <= 0.0f)
        {
            return cast;
        }
        const auto accept = [&cast](float fraction, const Vec2& normal)
        {
            if (fraction >= 0.0f && fraction <= 1.0f && (!cast.m_Hit || fraction < cast.m_Fraction))
            {
                cast.m_Hit = true;
                cast.m_Fraction = fraction;
                cast.m_Normal = normal;
            }
        };
        for (size_t i = 0; i < vHull.size(); ++i)
        {
            const Vec2& start = vHull[i];
            const Vec2& end = vHull[(i + 1) % vHull.size()];
            const Vec2 normal = EdgeNormal(start, end);
            const float speed = Dot(translation, normal);
            if (speed < 0.0f)
            {
                const float fraction = (Dot(start, normal) + radius) / speed;
                const float along = Dot(translation * fraction - start, end - start);
                if (along >= 0.0f && along <= Dot(end - start, end - start))
                {
                    accept(fraction, normal);
                }
            }
            if (radius > 0.0f)
            {
                const float halfB = -Dot(translation, start);
                const float discriminant = halfB * halfB - length * length * (Dot(start, start) - radius * radius);
                if (discriminant >= 0.0f)
                {
                    const float fraction = (-halfB - std::sqrt(discriminant)) / (length * length);
                    accept(fraction, (translation * fraction - start) * (1.0f / radius));
                }
            }
        }
        return cast;
    }
} // quark::physics2d
