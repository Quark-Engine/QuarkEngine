#include "engine/particle_system.h"

#include "component.h"
#include "engine/asset_paths.h"
#include "engine/particle_emitter.h"
#include "engine/particle_geometry.h"
#include "engine/transform.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace quark
{
    namespace
    {
        constexpr int DEFAULT_TEXTURE_SIZE = 64;

        Texture2D CreateDefaultTexture()
        {
            Image image = GenImageColor(DEFAULT_TEXTURE_SIZE, DEFAULT_TEXTURE_SIZE, { 255, 255, 255, 0 });
            const float center = static_cast<float>(DEFAULT_TEXTURE_SIZE) * 0.5f;
            for (int y = 0; y < DEFAULT_TEXTURE_SIZE; ++y)
            {
                for (int x = 0; x < DEFAULT_TEXTURE_SIZE; ++x)
                {
                    const float offsetX = (static_cast<float>(x) + 0.5f - center) / center;
                    const float offsetY = (static_cast<float>(y) + 0.5f - center) / center;
                    const float falloff =
                        std::clamp(1.0f - std::sqrt(offsetX * offsetX + offsetY * offsetY), 0.0f, 1.0f);
                    const float alpha = falloff * falloff * (3.0f - 2.0f * falloff);
                    ImageDrawPixel(&image, x, y,
                                   { 255, 255, 255, static_cast<unsigned char>(std::lround(alpha * 255.0f)) });
                }
            }
            const Texture2D texture = LoadTextureFromImage(image);
            UnloadImage(image);
            return texture;
        }
    } // anonymous

    CParticleSystem& CParticleSystem::Get()
    {
        static CParticleSystem s_Instance;
        return s_Instance;
    }

    CParticleEmitter& CParticleSystem::Awake(CParticleSystemComponent& component)
    {
        const bool created = !component.GetEmitter();
        CParticleEmitter& emitter = component.EnsureEmitter();
        if (created && component.m_Enabled && component.m_Settings.m_Main.m_PlayOnAwake)
        {
            emitter.Play(component.m_Settings);
        }
        return emitter;
    }

    void CParticleSystem::Update(CScene& scene, const Vec3& gravity, float deltaTime)
    {
        for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
        {
            CParticleSystemComponent* pComponent =
                scene.m_vEntities[static_cast<size_t>(i)].Get<CParticleSystemComponent>();
            if (!pComponent)
            {
                continue;
            }
            if (!pComponent->m_Enabled)
            {
                pComponent->ResetEmitter();
                continue;
            }
            Awake(*pComponent).Update(pComponent->m_Settings, ComposeWorld(scene, i), gravity, deltaTime);
        }
    }

    void CParticleSystem::StopAll(CScene& scene)
    {
        for (CEntity& entity : scene.m_vEntities)
        {
            if (CParticleSystemComponent* pComponent = entity.Get<CParticleSystemComponent>())
            {
                pComponent->ResetEmitter();
            }
        }
    }

    void CParticleSystem::Render(const CParticleSystemComponent& component, const Mat4& world, const Camera3D& camera,
                                 const SFog3D& fog)
    {
        if (!component.GetEmitter())
        {
            return;
        }
        const SParticleSettings& settings = component.m_Settings;
        m_vVertices.clear();
        particles::BuildQuads(settings, component.GetEmitter()->GetParticles(), world, camera, m_vVertices);
        if (m_vVertices.empty())
        {
            return;
        }
        const Texture2D texture = AcquireTexture(settings.m_Renderer.m_Texture);
        const bool additive = settings.m_Renderer.m_BlendMode == EParticleBlendMode::ADDITIVE;
        SFog3D particleFog = fog;
        if (additive)
        {
            particleFog.m_Color = BLACK;
        }
        BeginBlendMode(additive ? BLEND_ADDITIVE : BLEND_ALPHA);
        DrawTexturedTriangles3D(texture, m_vVertices.data(), static_cast<int>(m_vVertices.size()), particleFog);
        EndBlendMode();
    }

    Texture2D CParticleSystem::AcquireTexture(const std::string& path)
    {
        const std::string resolvedPath = path.empty() ? path : CAssetPaths::Get().Resolve(path);
        if (const auto it = m_Textures.find(resolvedPath); it != m_Textures.end())
        {
            return it->second;
        }
        Texture2D texture = {};
        if (path.empty())
        {
            texture = CreateDefaultTexture();
        }
        else
        {
            texture = LoadTexture(resolvedPath.c_str());
            if (texture.id == 0)
            {
                TraceLog(LogLevel::Error, "Particles",
                         TextFormat("[Particle System] Failed to load texture: %s", path.c_str()));
                texture = AcquireTexture("");
                m_vFailedTextures.push_back(resolvedPath);
            }
        }
        m_Textures.emplace(resolvedPath, texture);
        return texture;
    }

    void CParticleSystem::ReleaseTextures()
    {
        for (const std::string& path : m_vFailedTextures)
        {
            m_Textures.erase(path);
        }
        m_vFailedTextures.clear();
        for (auto& [path, texture] : m_Textures)
        {
            UnloadTexture(texture);
        }
        m_Textures.clear();
    }

    void CParticleSystem::Shutdown()
    {
        ReleaseTextures();
        m_vVertices.clear();
    }
} // quark
