#ifndef __ENGINE_PARTICLE_SYSTEM_H__
#define __ENGINE_PARTICLE_SYSTEM_H__

#include "QuarkCore/QuarkCore.hpp"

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
        void Render(const CParticleSystemComponent& component, const Mat4& world, const Camera3D& camera,
                    const SFog3D& fog);
        void Shutdown();

        CParticleEmitter& Awake(CParticleSystemComponent& component);

    private:
        Texture2D AcquireTexture(const std::string& path);
        void ReleaseTextures();

        std::unordered_map<std::string, Texture2D> m_Textures;
        std::vector<std::string> m_vFailedTextures;
        std::vector<ColoredVertex3D> m_vVertices;
    };
} // quark

#endif // __ENGINE_PARTICLE_SYSTEM_H__
