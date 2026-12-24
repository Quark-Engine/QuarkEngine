#ifndef __ENGINE_LIGHT_2D_GEOMETRY_H__
#define __ENGINE_LIGHT_2D_GEOMETRY_H__

#include "QuarkCore/QuarkCore.hpp"
#include "engine/tilemap_geometry.h"

#include <vector>

class CEntity;
class CLight2DComponent;
class CShadowCaster2DComponent;

namespace quark
{
    class CTileEdgeCache;

    struct SEdge2D
    {
        Vec2 m_Start = { 0.0f, 0.0f };
        Vec2 m_End = { 0.0f, 0.0f };
    };

    struct SLightFrame2D
    {
        Vec3 m_Center = { 0.0f, 0.0f, 0.0f };
        Vec2 m_Right = { 1.0f, 0.0f };
        Vec2 m_Up = { 0.0f, 1.0f };
        float m_Radius = 1.0f;

        Vec2 ToLocal(const Vec2& point) const;
        Vec3 ToWorld(const Vec2& local) const;
    };

    struct SShadow2D
    {
        std::vector<Vec2> m_vNear;
        std::vector<Vec2> m_vFar;
        Vec2 m_Slope = { 0.0f, 0.0f };

        bool IsEmpty() const;
        float GetSpread(const Vec2& point) const;
    };

    namespace lights_2d
    {
        constexpr float MIN_RADIUS = 0.01f;
        constexpr float MAX_RADIUS = 100000.0f;
        constexpr float MAX_INTENSITY = 1000.0f;
        constexpr float MAX_ANGLE = 360.0f;
        constexpr float MAX_SHADOW_SPREAD = 2.0f;

        SLightFrame2D MakeFrame(const CLight2DComponent& light, const Mat4& world);
        std::vector<SEdge2D> BuildTileEdges(const TTileCells& tiles);
        void AppendOutline(const std::vector<Vec2>& vPoints, std::vector<SEdge2D>& vOutEdges);
        std::vector<SEdge2D> TransformEdges(const std::vector<SEdge2D>& vEdges, const Vec2& scale, const Vec2& offset,
                                            const Mat4& world);
        std::vector<SEdge2D> BuildCasterEdges(const CEntity& entity, const CShadowCaster2DComponent& caster,
                                              const Mat4& world, CTileEdgeCache& tileEdges);
        SShadow2D BuildShadow(const Vec2& start, const Vec2& end);
        SShadow2D BuildEdgeShadow(const SLightFrame2D& frame, const SEdge2D& edge, bool selfShadows);
    } // lights_2d
} // quark

#endif // __ENGINE_LIGHT_2D_GEOMETRY_H__
