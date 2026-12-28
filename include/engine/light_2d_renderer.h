#ifndef __ENGINE_LIGHT_2D_RENDERER_H__
#define __ENGINE_LIGHT_2D_RENDERER_H__

#include "QuarkCore/QuarkCore.hpp"
#include "engine/light_2d_geometry.h"
#include "engine/tile_edge_cache.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <vector>

class CLight2DComponent;
class CScene;

namespace quark
{
    constexpr std::uint32_t ALL_LIGHT_2D_LAYERS = 0xFFFFFFFFu;

    enum class ELight2DView
    {
        SCENE = 0,
        PREVIEW = 1,
        GAME = 2,
        COUNT = 3
    };

    class CLight2DRenderer
    {
    public:
        static CLight2DRenderer& Get();

        void Initialize(const std::filesystem::path& shaderDirectory);
        void Unload();
        void Prepare(const CScene& scene, const Camera3D& camera, std::uint32_t visibleLayers, int width, int height,
                     ELight2DView view);
        void Prepare(const CScene& scene, const Camera3D& camera, std::uint32_t visibleLayers,
                     const RenderTexture2D& target, ELight2DView view);
        void EndView();
        SLightMap3D GetLightMap(int sortingLayerId) const;
        int GetLightCount() const;

    private:
        struct SVisibleLight
        {
            const CLight2DComponent* m_pLight = nullptr;
            SLightFrame2D m_Frame;
            SLightFrame2D m_ShadowFrame;
            std::vector<SColoredVertex2D> m_vVertices;
            std::vector<SShadow2D> m_vShadows;
            Vec2 m_ScreenMin = { 0.0f, 0.0f };
            Vec2 m_ScreenMax = { 0.0f, 0.0f };
            Vec4 m_ShadowTile = { 0.0f, 0.0f, 0.0f, 0.0f };
            Texture2D m_ShadowMap = {};
            float m_Brightness = 0.0f;

            bool IsDirectional() const;
        };

        struct SViewTargets
        {
            std::vector<RenderTexture2D> m_vLightMaps;
            RenderTexture2D m_ShadowMap = {};
            RenderTexture2D m_DirectionalShadowMap = {};
        };

        static bool Project(SVisibleLight& light, const Camera3D& camera, int width, int height);
        static void CoverView(SVisibleLight& light, const Camera3D& camera, int width, int height);
        void BuildShadows(const CScene& scene, std::uint32_t visibleLayers, std::vector<SVisibleLight>& vLights);
        void DrawShadowMap(RenderTexture2D& target, std::vector<SVisibleLight>& vLights, bool directional);
        void DrawLightMap(const RenderTexture2D& target, const Vec3& ambient,
                          const std::vector<const SVisibleLight*>& vLights, float scale);

        Shader m_Shader = {};
        int m_ColorLoc = -1;
        int m_ShapeLoc = -1;
        int m_ShadowTileLoc = -1;
        Texture2D m_White = {};
        std::array<SViewTargets, static_cast<size_t>(ELight2DView::COUNT)> m_aViews = {};
        std::map<int, SLightMap3D> m_LayerLightMaps;
        CTileEdgeCache m_TileEdges;
        int m_LightCount = 0;
    };
} // quark

#endif // __ENGINE_LIGHT_2D_RENDERER_H__
