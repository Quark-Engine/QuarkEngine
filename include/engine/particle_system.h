#ifndef __ENGINE_PARTICLE_SYSTEM_H__
#define __ENGINE_PARTICLE_SYSTEM_H__

#include "QuarkCore/QuarkCore.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class CParticleSystemComponent;
class CScene;

namespace quark
{
    class CParticleEmitter;

    class CParticleSystem
    {
    public:
        static CParticleSystem& Get();

        void Update(CScene& scene, const Vec3& gravity, float deltaTime);
        void StopAll(CScene& scene);
        void Render(const CScene& scene, const Camera3D& camera, std::uint32_t visibleLayers);
        void Shutdown();

        CParticleEmitter& Awake(CParticleSystemComponent& component);

    private:
        struct SRenderEntry
        {
            const CParticleSystemComponent* m_pComponent = nullptr;
            Mat4 m_World;
            float m_Depth = 0.0f;
        };

        Texture2D AcquireTexture(const std::string& path);
        void ReleaseTextures();

        std::unordered_map<std::string, Texture2D> m_Textures;
        std::vector<std::string> m_vFailedTextures;
        std::vector<SRenderEntry> m_vRenderEntries;
        std::vector<ColoredVertex3D> m_vVertices;
    };
} // quark

#endif // __ENGINE_PARTICLE_SYSTEM_H__
