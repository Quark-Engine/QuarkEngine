#include "engine/light_2d_geometry.h"

#include "component.h"
#include "engine/physics2d_geometry.h"
#include "engine/sprite_geometry.h"
#include "engine/sprite_system.h"
#include "engine/tile_edge_cache.h"
#include "entity.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace quark
{
    namespace
    {
        constexpr float MIN_CROSS = 1e-7f;
        constexpr float MIN_AXIS_LENGTH = 1e-5f;
        constexpr int CIRCLE_SEGMENTS = 32;
        constexpr float FRAME_STEPS_PER_OCTAVE = 8.0f;
        constexpr float MAX_DIRECTIONAL_SPREAD = 2.0f;
        constexpr int DIRECTIONAL_BANDS = 12;

        std::vector<Vec2> Clip(const std::vector<Vec2>& vPolygon, const Vec2& origin, const Vec2& direction)
        {
            std::vector<Vec2> vClipped;
            for (size_t i = 0; i < vPolygon.size(); ++i)
            {
                const Vec2& current = vPolygon[i];
                const Vec2& next = vPolygon[(i + 1) % vPolygon.size()];
                const float currentSide = physics2d::Cross(direction, current - origin);
                const float nextSide = physics2d::Cross(direction, next - origin);
                if (currentSide >= 0.0f)
                {
                    vClipped.push_back(current);
                }
                if ((currentSide > 0.0f && nextSide < 0.0f) || (currentSide < 0.0f && nextSide > 0.0f))
                {
                    vClipped.push_back(current + (next - current) * (currentSide / (currentSide - nextSide)));
                }
            }
            return vClipped;
        }

        void AppendRuns(std::map<std::pair<int, int>, std::vector<int>>& lines, bool isVertical,
                        std::vector<SEdge2D>& vOutEdges)
        {
            for (auto& [line, vPositions] : lines)
            {
                std::sort(vPositions.begin(), vPositions.end());
                size_t first = 0;
                while (first < vPositions.size())
                {
                    size_t last = first;
                    while (last + 1 < vPositions.size() && vPositions[last + 1] == vPositions[last] + 1)
                    {
                        ++last;
                    }
                    const float fixed = static_cast<float>(line.first);
                    const float from = static_cast<float>(vPositions[first]);
                    const float to = static_cast<float>(vPositions[last] + 1);
                    Vec2 start = isVertical ? Vec2{ fixed, from } : Vec2{ from, fixed };
                    Vec2 end = isVertical ? Vec2{ fixed, to } : Vec2{ to, fixed };
                    if (line.second < 0)
                    {
                        std::swap(start, end);
                    }
                    vOutEdges.push_back({ start, end });
                    first = last + 1;
                }
            }
        }

        void AppendShape(const CCollider2DComponent* pCollider, const Mat4& world, std::vector<SEdge2D>& vOutEdges)
        {
            if (!pCollider || !pCollider->m_Enabled)
            {
                return;
            }
            const physics2d::SShape shape = physics2d::MakeShape(*pCollider, world);
            std::vector<Vec2> vPoints(shape.m_aPoints.begin(), shape.m_aPoints.begin() + shape.m_PointCount);
            if (shape.m_PointCount == 1)
            {
                vPoints.clear();
                for (int i = 0; i < CIRCLE_SEGMENTS; ++i)
                {
                    const float angle = static_cast<float>(i) * 2.0f * PI / static_cast<float>(CIRCLE_SEGMENTS);
                    vPoints.push_back(shape.m_aPoints[0] + physics2d::Rotate({ shape.m_Radius, 0.0f }, angle));
                }
            }
            lights_2d::AppendOutline(vPoints, vOutEdges);
        }
    } // anonymous

    Vec2 SLightFrame2D::ToLocal(const Vec2& point) const
    {
        const Vec2 delta = { point.x - m_Center.x, point.y - m_Center.y };
        return { physics2d::Dot(delta, m_Right) / m_Radius, physics2d::Dot(delta, m_Up) / m_Radius };
    }

    Vec3 SLightFrame2D::ToWorld(const Vec2& local) const
    {
        const Vec2 offset = (m_Right * local.x + m_Up * local.y) * m_Radius;
        return { m_Center.x + offset.x, m_Center.y + offset.y, m_Center.z };
    }

    bool SShadow2D::IsEmpty() const
    {
        return m_vNear.size() < 3 && m_vFar.size() < 3;
    }

    float SShadow2D::GetSpread(const Vec2& point) const
    {
        return std::clamp(physics2d::Dot(m_Slope, point) - m_Offset, 0.0f, 1.0f);
    }

    float SShadow2D::GetOpacity(const Vec2& point) const
    {
        return 1.0f - std::clamp((physics2d::Dot(m_Slope, point) - m_Offset) * m_FadeRate, 0.0f, 1.0f);
    }

    namespace lights_2d
    {
        SLightFrame2D MakeFrame(const CLight2DComponent& light, const Mat4& world)
        {
            SLightFrame2D frame;
            frame.m_Center = { world.m[12], world.m[13], world.m[14] };
            frame.m_Radius = std::clamp(light.m_OuterRadius, MIN_RADIUS, MAX_RADIUS);
            const float length = std::hypot(world.m[4], world.m[5]);
            if (length > MIN_AXIS_LENGTH)
            {
                frame.m_Up = { world.m[4] / length, world.m[5] / length };
                frame.m_Right = { frame.m_Up.y, -frame.m_Up.x };
            }
            return frame;
        }

        SLightFrame2D MakeViewFrame(const std::vector<Vec2>& vPoints, float depth, int texels)
        {
            SLightFrame2D frame;
            frame.m_Center.z = depth;
            if (vPoints.empty())
            {
                return frame;
            }
            Vec2 low = vPoints.front();
            Vec2 high = vPoints.front();
            for (const Vec2& point : vPoints)
            {
                low = { std::min(low.x, point.x), std::min(low.y, point.y) };
                high = { std::max(high.x, point.x), std::max(high.y, point.y) };
            }
            const float extent = std::max({ high.x - low.x, high.y - low.y, MIN_RADIUS }) * 0.5f;
            const float steps = std::ceil(std::log2(extent) * FRAME_STEPS_PER_OCTAVE + 0.5f);
            frame.m_Radius = std::exp2(steps / FRAME_STEPS_PER_OCTAVE);
            const float texelSize = frame.m_Radius * 2.0f / static_cast<float>(std::max(texels, 1));
            frame.m_Center.x = std::round((low.x + high.x) * 0.5f / texelSize) * texelSize;
            frame.m_Center.y = std::round((low.y + high.y) * 0.5f / texelSize) * texelSize;
            return frame;
        }

        SLightFrame2D MakeDirectionalFrame(const SLightFrame2D& light, const SLightFrame2D& view)
        {
            SLightFrame2D frame = light;
            frame.m_Center = view.m_Center;
            frame.m_Radius = view.m_Radius * std::sqrt(2.0f);
            return frame;
        }

        std::vector<SEdge2D> BuildTileEdges(const TTileCells& tiles)
        {
            std::map<std::pair<int, int>, std::vector<int>> rows;
            std::map<std::pair<int, int>, std::vector<int>> columns;
            for (const auto& [cell, tile] : tiles)
            {
                if (!tiles.contains({ cell.m_X, cell.m_Y - 1 }))
                {
                    rows[{ cell.m_Y, 1 }].push_back(cell.m_X);
                }
                if (!tiles.contains({ cell.m_X, cell.m_Y + 1 }))
                {
                    rows[{ cell.m_Y + 1, -1 }].push_back(cell.m_X);
                }
                if (!tiles.contains({ cell.m_X + 1, cell.m_Y }))
                {
                    columns[{ cell.m_X + 1, 1 }].push_back(cell.m_Y);
                }
                if (!tiles.contains({ cell.m_X - 1, cell.m_Y }))
                {
                    columns[{ cell.m_X, -1 }].push_back(cell.m_Y);
                }
            }
            std::vector<SEdge2D> vEdges;
            AppendRuns(rows, false, vEdges);
            AppendRuns(columns, true, vEdges);
            return vEdges;
        }

        void AppendOutline(const std::vector<Vec2>& vPoints, std::vector<SEdge2D>& vOutEdges)
        {
            if (vPoints.size() < 3)
            {
                return;
            }
            float area = 0.0f;
            for (size_t i = 0; i < vPoints.size(); ++i)
            {
                area += physics2d::Cross(vPoints[i] - vPoints[0], vPoints[(i + 1) % vPoints.size()] - vPoints[0]);
            }
            for (size_t i = 0; i < vPoints.size(); ++i)
            {
                const Vec2& start = vPoints[i];
                const Vec2& end = vPoints[(i + 1) % vPoints.size()];
                vOutEdges.push_back(area >= 0.0f ? SEdge2D{ start, end } : SEdge2D{ end, start });
            }
        }

        std::vector<SEdge2D> TransformEdges(const std::vector<SEdge2D>& vEdges, const Vec2& scale, const Vec2& offset,
                                            const Mat4& world)
        {
            const bool isMirrored = world.m[0] * world.m[5] - world.m[1] * world.m[4] < 0.0f;
            const auto transform = [&world, &scale, &offset](const Vec2& point)
            {
                const Vec3 moved =
                    Vec3(world * Vec3{ point.x * scale.x + offset.x, point.y * scale.y + offset.y, 0.0f });
                return Vec2{ moved.x, moved.y };
            };
            std::vector<SEdge2D> vTransformed;
            vTransformed.reserve(vEdges.size());
            for (const SEdge2D& edge : vEdges)
            {
                const Vec2 start = transform(edge.m_Start);
                const Vec2 end = transform(edge.m_End);
                vTransformed.push_back(isMirrored ? SEdge2D{ end, start } : SEdge2D{ start, end });
            }
            return vTransformed;
        }

        std::vector<SEdge2D> BuildCasterEdges(const CEntity& entity, const CShadowCaster2DComponent& caster,
                                              const Mat4& world, CTileEdgeCache& tileEdges)
        {
            std::vector<SEdge2D> vEdges;
            const CTilemapComponent* pTilemap = entity.Get<CTilemapComponent>();
            if (caster.m_Source == EShadowCaster2DSource::COLLIDER)
            {
                AppendShape(entity.Get<CBoxCollider2DComponent>(), world, vEdges);
                AppendShape(entity.Get<CCircleCollider2DComponent>(), world, vEdges);
                const CTilemapCollider2DComponent* pCollider = entity.Get<CTilemapCollider2DComponent>();
                if (pTilemap && pCollider && pCollider->m_Enabled)
                {
                    return TransformEdges(tileEdges.GetEdges(*pTilemap), tilemaps::ClampCellSize(pTilemap->m_CellSize),
                                          pCollider->m_Offset, world);
                }
                return vEdges;
            }
            if (pTilemap && pTilemap->m_Enabled)
            {
                return TransformEdges(tileEdges.GetEdges(*pTilemap), tilemaps::ClampCellSize(pTilemap->m_CellSize),
                                      { 0.0f, 0.0f }, world);
            }
            const CSpriteRendererComponent* pRenderer = entity.Get<CSpriteRendererComponent>();
            if (!pRenderer || !pRenderer->m_Enabled)
            {
                return vEdges;
            }
            const SSprite sprite = CSpriteSystem::Get().GetSprite(*pRenderer);
            if (sprite.m_IsValid)
            {
                std::vector<Vec2> vPoints;
                for (const Vec3& corner : sprites::WorldCorners(sprite, pRenderer->m_FlipX, pRenderer->m_FlipY, world))
                {
                    vPoints.push_back({ corner.x, corner.y });
                }
                AppendOutline(vPoints, vEdges);
            }
            return vEdges;
        }

        SShadow2D BuildShadow(const Vec2& start, const Vec2& end)
        {
            const float cross = physics2d::Cross(start, end);
            if (std::fabs(cross) < MIN_CROSS)
            {
                return {};
            }
            const Vec2& first = cross > 0.0f ? start : end;
            const Vec2& second = cross > 0.0f ? end : start;
            const Vec2 origin = { 0.0f, 0.0f };
            const Vec2 farOrigin = first * (1.0f + MAX_SHADOW_SPREAD);
            std::vector<Vec2> vPolygon = { { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } };
            vPolygon = Clip(vPolygon, origin, first);
            vPolygon = Clip(vPolygon, origin, second * -1.0f);
            vPolygon = Clip(vPolygon, first, first - second);

            SShadow2D shadow;
            shadow.m_vNear = Clip(vPolygon, farOrigin, second - first);
            shadow.m_vFar = Clip(vPolygon, farOrigin, first - second);
            shadow.m_Slope =
                Vec2{ second.y - first.y, first.x - second.x } * (1.0f / (std::fabs(cross) * MAX_SHADOW_SPREAD));
            shadow.m_Offset = 1.0f / MAX_SHADOW_SPREAD;
            shadow.m_Depth = std::fabs(cross) / std::hypot(second.x - first.x, second.y - first.y);
            return shadow;
        }

        SShadow2D BuildEdgeShadow(const SLightFrame2D& frame, const SEdge2D& edge, bool selfShadows)
        {
            const Vec2 start = frame.ToLocal(edge.m_Start);
            const Vec2 end = frame.ToLocal(edge.m_End);
            const bool isOutside = std::max(start.x, end.x) < -1.0f || std::min(start.x, end.x) > 1.0f ||
                std::max(start.y, end.y) < -1.0f || std::min(start.y, end.y) > 1.0f;
            const bool facesLight = physics2d::Cross(start, end) < 0.0f;
            if (isOutside || facesLight != selfShadows)
            {
                return {};
            }
            return BuildShadow(start, end);
        }

        float GetDirectionalSpreadDistance(float length)
        {
            return std::min(length, MAX_DIRECTIONAL_SPREAD);
        }

        void AppendDirectionalShadow(const Vec2& start, const Vec2& end, float length, const std::vector<Vec2>& vView,
                                     std::vector<SShadow2D>& vOutShadows)
        {
            const Vec2& left = start.x <= end.x ? start : end;
            const Vec2& right = start.x <= end.x ? end : start;
            const float width = right.x - left.x;
            const float spreadDistance = GetDirectionalSpreadDistance(length);
            if (width < MIN_CROSS || spreadDistance <= 0.0f)
            {
                return;
            }
            const Vec2 along = right - left;
            const Vec2 back = left - right;
            std::vector<Vec2> vRemaining = Clip(vView, left, { 0.0f, -1.0f });
            vRemaining = Clip(vRemaining, right, { 0.0f, 1.0f });
            vRemaining = Clip(vRemaining, left, along);

            SShadow2D shadow;
            shadow.m_Slope = Vec2{ -along.y / width, 1.0f } * (1.0f / spreadDistance);
            shadow.m_Offset = physics2d::Dot(shadow.m_Slope, left);
            shadow.m_FadeRate = spreadDistance / length;
            for (int band = 0; band < DIRECTIONAL_BANDS && vRemaining.size() >= 3; ++band)
            {
                const float bandEnd = length * static_cast<float>(band + 1) / static_cast<float>(DIRECTIONAL_BANDS);
                const Vec2 bandOrigin = { left.x, left.y + bandEnd };
                shadow.m_vNear = Clip(vRemaining, bandOrigin, back);
                shadow.m_Depth = static_cast<float>(band);
                if (!shadow.IsEmpty())
                {
                    vOutShadows.push_back(shadow);
                }
                vRemaining = Clip(vRemaining, bandOrigin, along);
            }
        }

        void AppendDirectionalEdgeShadow(const SLightFrame2D& frame, const SLightFrame2D& view, const SEdge2D& edge,
                                         float length, bool selfShadows, std::vector<SShadow2D>& vOutShadows)
        {
            const Vec2 start = frame.ToLocal(edge.m_Start);
            const Vec2 end = frame.ToLocal(edge.m_End);
            const float localLength = length / frame.m_Radius;
            const bool isOutside = std::max(start.x, end.x) < -1.0f || std::min(start.x, end.x) > 1.0f ||
                std::max(start.y, end.y) + localLength < -1.0f || std::min(start.y, end.y) > 1.0f;
            const bool facesLight = start.x < end.x;
            if (isOutside || (facesLight && !selfShadows))
            {
                return;
            }
            std::vector<Vec2> vView;
            for (const Vec2& corner :
                 { Vec2{ -1.0f, -1.0f }, Vec2{ 1.0f, -1.0f }, Vec2{ 1.0f, 1.0f }, Vec2{ -1.0f, 1.0f } })
            {
                const Vec3 world = view.ToWorld(corner);
                vView.push_back(frame.ToLocal({ world.x, world.y }));
            }
            AppendDirectionalShadow(start, end, localLength, vView, vOutShadows);
        }
    } // lights_2d
} // quark
