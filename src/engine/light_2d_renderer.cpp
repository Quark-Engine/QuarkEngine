#include "engine/light_2d_renderer.h"

#include "component.h"
#include "engine/physics2d_geometry.h"
#include "engine/post_process_renderer.h"
#include "engine/profiler.h"
#include "engine/transform.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <set>
#include <string>

namespace quark
{
    namespace
    {
        constexpr int SHADOW_MAP_SIZE = 2048;
        constexpr int MIN_SHADOW_TILES_PER_SIDE = 2;
        constexpr int MAX_SHADOW_TILES_PER_SIDE = 16;
        constexpr int PERSPECTIVE_CELLS = 16;
        constexpr float MAX_LIGHT_SCALE = 8.0f;
        constexpr float MAX_LIGHT_SIZE = 0.125f;
        constexpr float FULL_CIRCLE = 4.0f;
        constexpr float NEAR_DISTANCE = 0.05f;
        constexpr float FACING_TOLERANCE = 0.0001f;

        struct SCaster
        {
            std::vector<SEdge2D> m_vEdges;
            Vec2 m_Min = { FLT_MAX, FLT_MAX };
            Vec2 m_Max = { -FLT_MAX, -FLT_MAX };
            bool m_SelfShadows = false;
        };

        bool IsLayerVisible(std::uint32_t visibleLayers, const CEntity& entity)
        {
            return entity.m_Layer < 0 || entity.m_Layer >= 32 || (visibleLayers >> entity.m_Layer & 1u) != 0;
        }

        Vec3 LightColor(const CLight2DComponent& light)
        {
            const float scale = std::clamp(light.m_Intensity, 0.0f, lights_2d::MAX_INTENSITY) *
                static_cast<float>(light.m_Color.a) / (255.0f * 255.0f);
            return Vec3{ static_cast<float>(light.m_Color.r), static_cast<float>(light.m_Color.g),
                         static_cast<float>(light.m_Color.b) } *
                scale;
        }

        float MaxComponent(const Vec3& color)
        {
            return std::max({ color.x, color.y, color.z });
        }

        std::set<int> CollectLitLayers(const CScene& scene, std::uint32_t visibleLayers)
        {
            std::set<int> layers;
            for (const CEntity& entity : scene.m_vEntities)
            {
                if (!IsLayerVisible(visibleLayers, entity))
                {
                    continue;
                }
                const CSpriteRendererComponent* pSprite = entity.Get<CSpriteRendererComponent>();
                if (pSprite && pSprite->m_Enabled && pSprite->m_IsLit)
                {
                    layers.insert(pSprite->m_SortingLayerId);
                }
                const CTilemapComponent* pTilemap = entity.Get<CTilemapComponent>();
                if (pTilemap && pTilemap->m_Enabled && pTilemap->m_IsLit)
                {
                    layers.insert(pTilemap->m_SortingLayerId);
                }
            }
            return layers;
        }

        SColoredVertex2D MakeShadowVertex(const Vec2& position, float spread)
        {
            const unsigned char value = static_cast<unsigned char>(std::lround(127.5f + 127.5f * spread));
            return { position, { 0.5f, 0.5f }, { value, value, value, 255 } };
        }
    } // anonymous

    CLight2DRenderer& CLight2DRenderer::Get()
    {
        static CLight2DRenderer s_Instance;
        return s_Instance;
    }

    void CLight2DRenderer::Initialize(const std::filesystem::path& shaderDirectory)
    {
        Unload();
        const RendererType backend = GetCurrentBackend();
        const bool isDirect3D = backend == RendererType::D3D11 || backend == RendererType::D3D12;
        const std::string suffix = backend == RendererType::Vulkan ? "_vulkan" : (isDirect3D ? "_d3d11" : "");
        const std::string vertexPath = (shaderDirectory / ("light_2d" + suffix + ".vs")).string();
        const std::string fragmentPath = (shaderDirectory / ("light_2d" + suffix + ".fs")).string();
        m_Shader = LoadShader(vertexPath.c_str(), fragmentPath.c_str());
        if (m_Shader.id == 0)
        {
            return;
        }
        m_ColorLoc = GetShaderLocation(m_Shader, "lightColor");
        m_ShapeLoc = GetShaderLocation(m_Shader, "lightShape");
        m_ShadowTileLoc = GetShaderLocation(m_Shader, "shadowTile");
        const Image image = GenImageColor(2, 2, WHITE);
        m_White = LoadTextureFromImage(image);
        UnloadImage(image);
    }

    void CLight2DRenderer::Unload()
    {
        for (SViewTargets& targets : m_aViews)
        {
            for (RenderTexture2D& target : targets.m_vLightMaps)
            {
                CPostProcessRenderer::UnloadTarget(target);
            }
            targets.m_vLightMaps.clear();
            CPostProcessRenderer::UnloadTarget(targets.m_ShadowMap);
        }
        if (m_White.id != 0)
        {
            UnloadTexture(m_White);
            m_White = {};
        }
        if (m_Shader.id != 0)
        {
            UnloadShader(m_Shader);
            m_Shader = {};
        }
        m_LayerLightMaps.clear();
        m_TileEdges.Clear();
    }

    void CLight2DRenderer::Prepare(const CScene& scene, const Camera3D& camera, std::uint32_t visibleLayers,
                                   const RenderTexture2D& target, ELight2DView view)
    {
        Prepare(scene, camera, visibleLayers, target.texture.width, target.texture.height, view);
    }

    void CLight2DRenderer::Prepare(const CScene& scene, const Camera3D& camera, std::uint32_t visibleLayers, int width,
                                   int height, ELight2DView view)
    {
        m_LayerLightMaps.clear();
        const bool hasLights = std::any_of(scene.m_vEntities.begin(), scene.m_vEntities.end(),
                                           [](const CEntity& entity)
                                           {
                                               return entity.Get<CLight2DComponent>() != nullptr;
                                           });
        if (!hasLights || m_Shader.id == 0 || width <= 0 || height <= 0)
        {
            return;
        }
        const std::set<int> layers = CollectLitLayers(scene, visibleLayers);
        if (layers.empty())
        {
            return;
        }
        const SProfilerScope profilerScope("2D Lights", EProfilerCategory::RENDERING);

        std::vector<const CLight2DComponent*> vGlobalLights;
        std::vector<SVisibleLight> vLights;
        for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
        {
            const CEntity& entity = scene.m_vEntities[static_cast<size_t>(i)];
            const CLight2DComponent* pLight = entity.Get<CLight2DComponent>();
            if (!pLight || !pLight->m_Enabled || !IsLayerVisible(visibleLayers, entity))
            {
                continue;
            }
            const float brightness = MaxComponent(LightColor(*pLight));
            const bool isUsed = std::any_of(layers.begin(), layers.end(),
                                            [pLight](int layerId)
                                            {
                                                return pLight->AffectsLayer(layerId);
                                            });
            if (brightness <= 0.0f || !isUsed)
            {
                continue;
            }
            if (pLight->m_Type == ELight2DType::GLOBAL)
            {
                vGlobalLights.push_back(pLight);
                continue;
            }
            SVisibleLight light;
            light.m_pLight = pLight;
            light.m_Frame = lights_2d::MakeFrame(*pLight, ComposeWorld(scene, i));
            light.m_Brightness = brightness;
            if (Project(light, camera, width, height))
            {
                vLights.push_back(std::move(light));
            }
        }

        SViewTargets& targets = m_aViews[static_cast<size_t>(view)];
        BuildShadows(scene, visibleLayers, vLights);
        DrawShadowMap(targets, vLights);
        const Texture2D shadowMap = targets.m_ShadowMap.id != 0 ? targets.m_ShadowMap.texture : m_White;

        std::map<std::vector<bool>, SLightMap3D> groups;
        for (const int layerId : layers)
        {
            std::vector<bool> vAffecting;
            for (const CLight2DComponent* pLight : vGlobalLights)
            {
                vAffecting.push_back(pLight->AffectsLayer(layerId));
            }
            for (const SVisibleLight& light : vLights)
            {
                vAffecting.push_back(light.m_pLight->AffectsLayer(layerId));
            }
            if (const auto it = groups.find(vAffecting); it != groups.end())
            {
                m_LayerLightMaps[layerId] = it->second;
                continue;
            }

            Vec3 ambient = { 0.0f, 0.0f, 0.0f };
            for (size_t i = 0; i < vGlobalLights.size(); ++i)
            {
                if (vAffecting[i])
                {
                    ambient = ambient + LightColor(*vGlobalLights[i]);
                }
            }
            std::vector<const SVisibleLight*> vGroupLights;
            for (size_t i = 0; i < vLights.size(); ++i)
            {
                if (vAffecting[vGlobalLights.size() + i])
                {
                    vGroupLights.push_back(&vLights[i]);
                }
            }
            float brightest = 0.0f;
            for (const SVisibleLight* pLight : vGroupLights)
            {
                float overlapping = 0.0f;
                for (const SVisibleLight* pOther : vGroupLights)
                {
                    const bool overlaps = pLight->m_ScreenMin.x <= pOther->m_ScreenMax.x &&
                        pOther->m_ScreenMin.x <= pLight->m_ScreenMax.x &&
                        pLight->m_ScreenMin.y <= pOther->m_ScreenMax.y &&
                        pOther->m_ScreenMin.y <= pLight->m_ScreenMax.y;
                    overlapping += overlaps ? pOther->m_Brightness : 0.0f;
                }
                brightest = std::max(brightest, overlapping);
            }

            SLightMap3D lightMap;
            lightMap.m_Scale = std::clamp(MaxComponent(ambient) + brightest, 1.0f, MAX_LIGHT_SCALE);
            const size_t targetIndex = groups.size();
            if (targets.m_vLightMaps.size() <= targetIndex)
            {
                targets.m_vLightMaps.resize(targetIndex + 1);
            }
            RenderTexture2D& target = targets.m_vLightMaps[targetIndex];
            if (CPostProcessRenderer::EnsureTarget(target, width, height))
            {
                DrawLightMap(target, shadowMap, ambient, vGroupLights, lightMap.m_Scale);
                lightMap.m_Texture = target.texture;
            }
            groups.emplace(std::move(vAffecting), lightMap);
            m_LayerLightMaps[layerId] = lightMap;
        }
    }

    void CLight2DRenderer::EndView()
    {
        if (!m_LayerLightMaps.empty())
        {
            m_LayerLightMaps.clear();
            m_TileEdges.EndFrame();
        }
    }

    SLightMap3D CLight2DRenderer::GetLightMap(int sortingLayerId) const
    {
        const auto it = m_LayerLightMaps.find(sortingLayerId);
        return it != m_LayerLightMaps.end() ? it->second : SLightMap3D{};
    }

    bool CLight2DRenderer::Project(SVisibleLight& light, const Camera3D& camera, int width, int height)
    {
        const Vec3 forward = (camera.target - camera.position).normalized();
        const bool isFacing = std::fabs(forward.x) < FACING_TOLERANCE && std::fabs(forward.y) < FACING_TOLERANCE;
        const bool isOrthographic = camera.projection == CAMERA_ORTHOGRAPHIC;
        const int cells = isOrthographic || isFacing ? 1 : PERSPECTIVE_CELLS;
        light.m_ScreenMin = { FLT_MAX, FLT_MAX };
        light.m_ScreenMax = { -FLT_MAX, -FLT_MAX };
        const auto makeVertex = [&](int x, int y, SColoredVertex2D& outVertex)
        {
            const Vec2 texCoord = { static_cast<float>(x) / static_cast<float>(cells),
                                    static_cast<float>(y) / static_cast<float>(cells) };
            const Vec3 position = light.m_Frame.ToWorld({ texCoord.x * 2.0f - 1.0f, 1.0f - texCoord.y * 2.0f });
            if (!isOrthographic && (position - camera.position).dot(forward) < NEAR_DISTANCE)
            {
                return false;
            }
            outVertex = { GetWorldToScreenEx(position, camera, width, height), texCoord, WHITE };
            return true;
        };
        for (int y = 0; y < cells; ++y)
        {
            for (int x = 0; x < cells; ++x)
            {
                std::array<SColoredVertex2D, 4> aCorners = {};
                if (!makeVertex(x, y, aCorners[0]) || !makeVertex(x, y + 1, aCorners[1]) ||
                    !makeVertex(x + 1, y + 1, aCorners[2]) || !makeVertex(x + 1, y, aCorners[3]))
                {
                    continue;
                }
                for (const SColoredVertex2D& corner : aCorners)
                {
                    light.m_ScreenMin = { std::min(light.m_ScreenMin.x, corner.m_Position.x),
                                          std::min(light.m_ScreenMin.y, corner.m_Position.y) };
                    light.m_ScreenMax = { std::max(light.m_ScreenMax.x, corner.m_Position.x),
                                          std::max(light.m_ScreenMax.y, corner.m_Position.y) };
                }
                for (const size_t index : { 0, 1, 2, 0, 2, 3 })
                {
                    light.m_vVertices.push_back(aCorners[index]);
                }
            }
        }
        return !light.m_vVertices.empty() && light.m_ScreenMax.x >= 0.0f && light.m_ScreenMax.y >= 0.0f &&
            light.m_ScreenMin.x <= static_cast<float>(width) && light.m_ScreenMin.y <= static_cast<float>(height);
    }

    void CLight2DRenderer::BuildShadows(const CScene& scene, std::uint32_t visibleLayers,
                                        std::vector<SVisibleLight>& vLights)
    {
        const auto castsShadows = [](const SVisibleLight& light)
        {
            return light.m_pLight->m_CastsShadows && light.m_pLight->m_ShadowStrength > 0.0f;
        };
        if (std::none_of(vLights.begin(), vLights.end(), castsShadows))
        {
            return;
        }
        std::vector<SCaster> vCasters;
        for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
        {
            const CEntity& entity = scene.m_vEntities[static_cast<size_t>(i)];
            const CShadowCaster2DComponent* pCaster = entity.Get<CShadowCaster2DComponent>();
            if (!pCaster || !pCaster->m_Enabled || !IsLayerVisible(visibleLayers, entity))
            {
                continue;
            }
            SCaster caster;
            caster.m_SelfShadows = pCaster->m_SelfShadows;
            caster.m_vEdges = lights_2d::BuildCasterEdges(entity, *pCaster, ComposeWorld(scene, i), m_TileEdges);
            for (const SEdge2D& edge : caster.m_vEdges)
            {
                caster.m_Min = { std::min({ caster.m_Min.x, edge.m_Start.x, edge.m_End.x }),
                                 std::min({ caster.m_Min.y, edge.m_Start.y, edge.m_End.y }) };
                caster.m_Max = { std::max({ caster.m_Max.x, edge.m_Start.x, edge.m_End.x }),
                                 std::max({ caster.m_Max.y, edge.m_Start.y, edge.m_End.y }) };
            }
            vCasters.push_back(std::move(caster));
        }
        for (SVisibleLight& light : vLights)
        {
            if (!castsShadows(light))
            {
                continue;
            }
            const Vec3& center = light.m_Frame.m_Center;
            const float radius = light.m_Frame.m_Radius;
            for (const SCaster& caster : vCasters)
            {
                if (caster.m_Min.x > center.x + radius || caster.m_Max.x < center.x - radius ||
                    caster.m_Min.y > center.y + radius || caster.m_Max.y < center.y - radius)
                {
                    continue;
                }
                for (const SEdge2D& edge : caster.m_vEdges)
                {
                    SShadow2D shadow = lights_2d::BuildEdgeShadow(light.m_Frame, edge, caster.m_SelfShadows);
                    if (!shadow.IsEmpty())
                    {
                        light.m_vShadows.push_back(std::move(shadow));
                    }
                }
            }
        }
    }

    void CLight2DRenderer::DrawShadowMap(SViewTargets& targets, std::vector<SVisibleLight>& vLights)
    {
        const int shadowed = static_cast<int>(std::count_if(vLights.begin(), vLights.end(),
                                                            [](const SVisibleLight& light)
                                                            {
                                                                return !light.m_vShadows.empty();
                                                            }));
        if (shadowed == 0 || !CPostProcessRenderer::EnsureTarget(targets.m_ShadowMap, SHADOW_MAP_SIZE, SHADOW_MAP_SIZE))
        {
            return;
        }
        const int tilesPerSide = std::clamp(static_cast<int>(std::ceil(std::sqrt(static_cast<float>(shadowed)))),
                                            MIN_SHADOW_TILES_PER_SIDE, MAX_SHADOW_TILES_PER_SIDE);
        const float tileScale = 1.0f / static_cast<float>(tilesPerSide);
        int tile = 0;
        std::vector<SColoredVertex2D> vVertices;
        for (SVisibleLight& light : vLights)
        {
            if (light.m_vShadows.empty() || tile >= tilesPerSide * tilesPerSide)
            {
                continue;
            }
            const Vec2 origin = { static_cast<float>(tile % tilesPerSide) * tileScale,
                                  static_cast<float>(tile / tilesPerSide) * tileScale };
            ++tile;
            light.m_ShadowTile = { origin.x, origin.y, tileScale,
                                   std::clamp(light.m_pLight->m_ShadowSoftness, 0.0f, 1.0f) * MAX_LIGHT_SIZE *
                                       lights_2d::MAX_SHADOW_SPREAD };
            const auto toPixels = [&origin, tileScale](const Vec2& local)
            {
                return Vec2{ origin.x + (local.x * 0.5f + 0.5f) * tileScale,
                             origin.y + (0.5f - local.y * 0.5f) * tileScale } *
                    static_cast<float>(SHADOW_MAP_SIZE);
            };
            std::stable_sort(light.m_vShadows.begin(), light.m_vShadows.end(),
                             [](const SShadow2D& first, const SShadow2D& second)
                             {
                                 return std::hypot(first.m_Slope.x, first.m_Slope.y) <
                                     std::hypot(second.m_Slope.x, second.m_Slope.y);
                             });
            for (const SShadow2D& shadow : light.m_vShadows)
            {
                for (const std::vector<Vec2>* pPolygon : { &shadow.m_vFar, &shadow.m_vNear })
                {
                    const auto append = [&](const Vec2& point)
                    {
                        const float spread = pPolygon == &shadow.m_vFar ? 1.0f : shadow.GetSpread(point);
                        vVertices.push_back(MakeShadowVertex(toPixels(point), spread));
                    };
                    for (size_t i = 2; i < pPolygon->size(); ++i)
                    {
                        append((*pPolygon)[0]);
                        append((*pPolygon)[i]);
                        append((*pPolygon)[i - 1]);
                    }
                }
            }
        }
        BeginTextureMode(targets.m_ShadowMap);
        ClearBackground(BLACK);
        DrawTexturedTriangles(m_White, vVertices.data(), static_cast<int>(vVertices.size()));
        EndTextureMode();
    }

    void CLight2DRenderer::DrawLightMap(const RenderTexture2D& target, const Texture2D& shadowMap, const Vec3& ambient,
                                        const std::vector<const SVisibleLight*>& vLights, float scale)
    {
        const auto toByte = [scale](float value)
        {
            return static_cast<unsigned char>(std::lround(std::clamp(value / scale, 0.0f, 1.0f) * 255.0f));
        };
        BeginTextureMode(target);
        ClearBackground(Color{ toByte(ambient.x), toByte(ambient.y), toByte(ambient.z), 255 });
        BeginBlendMode(BLEND_ADDITIVE);
        for (const SVisibleLight* pLight : vLights)
        {
            const CLight2DComponent& light = *pLight->m_pLight;
            const Vec3 color = LightColor(light) * (1.0f / scale);
            const bool hasShadow = pLight->m_ShadowTile.z > 0.0f;
            const bool isSpot = light.m_Type == ELight2DType::SPOT && light.m_OuterAngle < lights_2d::MAX_ANGLE;
            const Vec4 shape = { std::clamp(light.m_InnerRadius / pLight->m_Frame.m_Radius, 0.0f, 1.0f),
                                 std::exp2(std::clamp(light.m_Falloff, 0.0f, 1.0f) * 4.0f - 2.0f),
                                 light.m_InnerAngle * 0.5f * DEG2RAD,
                                 isSpot ? light.m_OuterAngle * 0.5f * DEG2RAD : FULL_CIRCLE };
            BeginShaderMode(m_Shader);
            SetShaderValue(m_Shader, m_ColorLoc,
                           Vec4{ color.x, color.y, color.z, hasShadow ? light.m_ShadowStrength : 0.0f });
            SetShaderValue(m_Shader, m_ShapeLoc, shape);
            SetShaderValue(m_Shader, m_ShadowTileLoc, pLight->m_ShadowTile);
            DrawTexturedTriangles(shadowMap, pLight->m_vVertices.data(), static_cast<int>(pLight->m_vVertices.size()));
            EndShaderMode();
        }
        EndBlendMode();
        EndTextureMode();
    }
} // quark
