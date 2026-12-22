#ifndef __ENGINE_PARTICLE_EMITTER_H__
#define __ENGINE_PARTICLE_EMITTER_H__

#include "QuarkCore/QuarkCore.hpp"
#include "particle_settings.h"

#include <cstdint>
#include <vector>

namespace quark
{
    struct SParticle
    {
        Vec3 m_Position = { 0.0f, 0.0f, 0.0f };
        Vec3 m_Velocity = { 0.0f, 0.0f, 0.0f };
        float m_Age = 0.0f;
        float m_Lifetime = 1.0f;
        float m_Size = 1.0f;
        float m_Rotation = 0.0f;
        float m_AngularVelocity = 0.0f;
        float m_StartFrame = 0.0f;
        Color m_Color = { 255, 255, 255, 255 };
    };

    class CParticleEmitter
    {
    public:
        void Play(const SParticleSettings& settings);
        void Restart(const SParticleSettings& settings, const Mat4& world, const Vec3& gravity, float time,
                     std::uint32_t automaticSeed);
        void Stop(bool clear);
        void Pause();
        void Clear();
        void Emit(const SParticleSettings& settings, const Mat4& world, int count);
        void Update(const SParticleSettings& settings, const Mat4& world, const Vec3& gravity, float deltaTime);

        bool IsPlaying() const
        {
            return m_Playing && !m_Paused;
        }
        bool IsPaused() const
        {
            return m_Playing && m_Paused;
        }
        bool IsEmitting() const
        {
            return m_Playing && !m_Paused && m_Emitting;
        }
        bool IsAlive() const
        {
            return m_Playing;
        }
        float GetTime() const
        {
            return m_Time;
        }
        const std::vector<SParticle>& GetParticles() const
        {
            return m_vParticles;
        }

    private:
        float Random();
        Vec3 RandomDirection();
        void SeedRandom(const SParticleSettings& settings);
        void SeedRandom(const SParticleSettings& settings, std::uint32_t automaticSeed);
        void Begin(const SParticleSettings& settings);
        void Simulate(const SParticleSettings& settings, const Mat4& world, const Vec3& gravity, float duration);
        void AgeParticles(const SParticleSettings& settings, const Mat4& world, const Vec3& gravity, float step);
        void EmitOverStep(const SParticleSettings& settings, const Mat4& world, float step, float travelled);
        void EmitBursts(const SParticleSettings& settings, const Mat4& world, float from, float to);
        void Spawn(const SParticleSettings& settings, const Mat4& world, int count);
        void SampleShape(const SParticleShapeModule& shape, Vec3& outPosition, Vec3& outDirection);

        std::vector<SParticle> m_vParticles;
        Vec3 m_LastOrigin = { 0.0f, 0.0f, 0.0f };
        float m_Time = 0.0f;
        float m_Delay = 0.0f;
        float m_TimeCarry = 0.0f;
        float m_DistanceCarry = 0.0f;
        std::uint32_t m_RandomState = 0;
        bool m_HasLastOrigin = false;
        bool m_Playing = false;
        bool m_Paused = false;
        bool m_Emitting = false;
        bool m_PrewarmPending = false;
    };
} // quark

#endif // __ENGINE_PARTICLE_EMITTER_H__
