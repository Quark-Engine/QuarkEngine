#include "engine/particle_emitter.h"

#include "engine/particle_geometry.h"

#include <algorithm>
#include <cmath>
#include <random>

namespace quark
{
    namespace
    {
        constexpr float MAX_STEP = 1.0f / 30.0f;
        constexpr float MAX_FRAME_TIME = 1.0f;
        constexpr float MAX_STEP_COUNT = 600.0f;
        constexpr float MAX_SEEK_TIME = 120.0f;
        constexpr float TIME_EPSILON = 0.00001f;
        constexpr std::uint32_t SEED_MULTIPLIER = 2654435761u;
    } // anonymous

    float CParticleEmitter::Random()
    {
        m_RandomState ^= m_RandomState << 13;
        m_RandomState ^= m_RandomState >> 17;
        m_RandomState ^= m_RandomState << 5;
        return static_cast<float>(m_RandomState >> 8) / 16777216.0f;
    }

    Vec3 CParticleEmitter::RandomDirection()
    {
        const float z = Random() * 2.0f - 1.0f;
        const float angle = Random() * 360.0f * DEG2RAD;
        const float planar = std::sqrt(std::max(0.0f, 1.0f - z * z));
        return { planar * std::cos(angle), planar * std::sin(angle), z };
    }

    void CParticleEmitter::SeedRandom(const SParticleSettings& settings)
    {
        SeedRandom(settings, static_cast<std::uint32_t>(std::random_device{}()));
    }

    void CParticleEmitter::SeedRandom(const SParticleSettings& settings, std::uint32_t automaticSeed)
    {
        m_RandomState = settings.m_Main.m_AutoRandomSeed
            ? automaticSeed
            : static_cast<std::uint32_t>(settings.m_Main.m_RandomSeed) * SEED_MULTIPLIER;
        if (m_RandomState == 0)
        {
            m_RandomState = SEED_MULTIPLIER;
        }
    }

    void CParticleEmitter::Play(const SParticleSettings& settings)
    {
        if (m_Playing && m_Paused)
        {
            m_Paused = false;
            return;
        }
        if (m_Playing && m_Emitting)
        {
            return;
        }
        SeedRandom(settings);
        Begin(settings);
    }

    void CParticleEmitter::Restart(const SParticleSettings& settings, const Mat4& world, const Vec3& gravity,
                                   float time, std::uint32_t automaticSeed)
    {
        Clear();
        SeedRandom(settings, automaticSeed);
        Begin(settings);
        m_LastOrigin = particles::MatrixOrigin(world);
        m_HasLastOrigin = true;
        if (m_PrewarmPending)
        {
            m_PrewarmPending = false;
            Simulate(settings, world, gravity, settings.m_Main.m_Duration);
        }
        float remaining = time * settings.m_Main.m_SimulationSpeed;
        if (settings.m_Main.m_Loop && remaining > MAX_SEEK_TIME)
        {
            const float duration = std::max(particles::MIN_DURATION, settings.m_Main.m_Duration);
            remaining -= std::floor((remaining - MAX_SEEK_TIME) / duration) * duration;
        }
        const float chunk = std::max(MAX_FRAME_TIME, remaining / MAX_SEEK_TIME);
        while (remaining > TIME_EPSILON && m_Playing)
        {
            const float duration = std::min(remaining, chunk);
            Simulate(settings, world, gravity, duration);
            remaining -= duration;
        }
    }

    void CParticleEmitter::Begin(const SParticleSettings& settings)
    {
        m_PrewarmPending = settings.m_Main.m_Loop && settings.m_Main.m_Prewarm && m_vParticles.empty();
        m_Delay = m_PrewarmPending ? 0.0f : settings.m_Main.m_StartDelay.Evaluate(Random());
        m_Time = 0.0f;
        m_TimeCarry = 0.0f;
        m_DistanceCarry = 0.0f;
        m_Playing = true;
        m_Paused = false;
        m_Emitting = true;
    }

    void CParticleEmitter::Stop(bool clear)
    {
        m_Emitting = false;
        m_Paused = false;
        m_PrewarmPending = false;
        if (clear)
        {
            Clear();
        }
        if (m_vParticles.empty())
        {
            m_Playing = false;
            m_Time = 0.0f;
        }
    }

    void CParticleEmitter::Pause()
    {
        if (m_Playing)
        {
            m_Paused = true;
        }
    }

    void CParticleEmitter::Clear()
    {
        m_vParticles.clear();
    }

    void CParticleEmitter::Emit(const SParticleSettings& settings, const Mat4& world, int count)
    {
        if (count <= 0)
        {
            return;
        }
        if (m_RandomState == 0)
        {
            SeedRandom(settings);
        }
        Spawn(settings, world, count);
        m_Playing = m_Playing || !m_vParticles.empty();
    }

    void CParticleEmitter::Update(const SParticleSettings& settings, const Mat4& world, const Vec3& gravity,
                                  float deltaTime)
    {
        const Vec3 origin = particles::MatrixOrigin(world);
        if (!m_HasLastOrigin)
        {
            m_LastOrigin = origin;
            m_HasLastOrigin = true;
        }
        if (m_Playing && !m_Paused)
        {
            if (m_PrewarmPending)
            {
                m_PrewarmPending = false;
                m_LastOrigin = origin;
                Simulate(settings, world, gravity, settings.m_Main.m_Duration);
            }
            const float elapsed = std::clamp(deltaTime, 0.0f, MAX_FRAME_TIME) * settings.m_Main.m_SimulationSpeed;
            if (elapsed > 0.0f)
            {
                Simulate(settings, world, gravity, elapsed);
            }
        }
        m_LastOrigin = origin;
    }

    void CParticleEmitter::Simulate(const SParticleSettings& settings, const Mat4& world, const Vec3& gravity,
                                    float duration)
    {
        const float maxStep = std::max(MAX_STEP, duration / MAX_STEP_COUNT);
        const int stepCount = std::max(1, static_cast<int>(std::ceil(duration / maxStep - TIME_EPSILON)));
        const float step = duration / static_cast<float>(stepCount);
        const Vec3 travel = particles::MatrixOrigin(world) - m_LastOrigin;
        const float travelledPerStep = travel.length() / static_cast<float>(stepCount);
        Mat4 stepWorld = world;
        for (int i = 0; i < stepCount && m_Playing; ++i)
        {
            const Vec3 origin = m_LastOrigin + travel * (static_cast<float>(i + 1) / static_cast<float>(stepCount));
            stepWorld.m[12] = origin.x;
            stepWorld.m[13] = origin.y;
            stepWorld.m[14] = origin.z;
            AgeParticles(settings, stepWorld, gravity, step);
            const float waited = std::min(m_Delay, step);
            m_Delay -= waited;
            if (m_Emitting && step - waited > TIME_EPSILON)
            {
                EmitOverStep(settings, stepWorld, step - waited, travelledPerStep);
            }
            if (!m_Emitting && m_vParticles.empty())
            {
                m_Playing = false;
            }
        }
    }

    void CParticleEmitter::AgeParticles(const SParticleSettings& settings, const Mat4& world, const Vec3& gravity,
                                        float step)
    {
        if (m_vParticles.empty())
        {
            return;
        }
        const bool worldSpace = settings.m_Main.m_SimulationSpace == EParticleSimulationSpace::WORLD;
        const Vec3 worldAcceleration = gravity * settings.m_Main.m_GravityModifier;
        const Vec3 acceleration =
            worldSpace ? worldAcceleration : particles::WorldToLocalVector(world, worldAcceleration);
        const Vec3 drift = particles::ResolveDrift(settings, world);
        const float damping = settings.m_Velocity.m_Enabled ? std::exp(-settings.m_Velocity.m_Drag * step) : 1.0f;
        for (SParticle& particle : m_vParticles)
        {
            particle.m_Age += step;
            particle.m_Velocity += acceleration * step;
            particle.m_Velocity *= damping;
            const float lifeFraction = std::min(particle.m_Age / particle.m_Lifetime, 1.0f);
            particle.m_Position +=
                (particle.m_Velocity + drift) * (particles::ResolveSpeedModifier(settings, lifeFraction) * step);
            if (settings.m_RotationOverLifetime.m_Enabled)
            {
                particle.m_Rotation += particle.m_AngularVelocity * step;
            }
        }
        m_vParticles.erase(std::remove_if(m_vParticles.begin(), m_vParticles.end(),
                                          [](const SParticle& particle)
                                          {
                                              return particle.m_Age >= particle.m_Lifetime;
                                          }),
                           m_vParticles.end());
    }

    void CParticleEmitter::EmitOverStep(const SParticleSettings& settings, const Mat4& world, float step,
                                        float travelled)
    {
        const SParticleEmissionModule& emission = settings.m_Emission;
        const float duration = std::max(particles::MIN_DURATION, settings.m_Main.m_Duration);
        float remaining = step;
        while (remaining > TIME_EPSILON && m_Emitting)
        {
            const float slice = std::min(remaining, std::max(0.0f, duration - m_Time));
            const float from = m_Time;
            m_Time += slice;
            remaining -= slice;
            if (emission.m_Enabled)
            {
                m_TimeCarry += emission.m_RateOverTime * slice;
                const float count = std::floor(m_TimeCarry);
                m_TimeCarry -= count;
                Spawn(settings, world, static_cast<int>(count));
                EmitBursts(settings, world, from, m_Time);
            }
            if (m_Time >= duration - TIME_EPSILON)
            {
                m_Time = settings.m_Main.m_Loop ? 0.0f : duration;
                m_Emitting = settings.m_Main.m_Loop;
            }
        }
        if (emission.m_Enabled && emission.m_RateOverDistance > 0.0f)
        {
            m_DistanceCarry += emission.m_RateOverDistance * travelled;
            const float count = std::floor(m_DistanceCarry);
            m_DistanceCarry -= count;
            Spawn(settings, world,
                  static_cast<int>(std::min(count, static_cast<float>(particles::MAX_PARTICLE_LIMIT))));
        }
    }

    void CParticleEmitter::EmitBursts(const SParticleSettings& settings, const Mat4& world, float from, float to)
    {
        for (const SParticleBurst& burst : settings.m_Emission.m_vBursts)
        {
            const float interval = std::max(particles::MIN_BURST_INTERVAL, burst.m_Interval);
            const int firstCycle = std::max(0, static_cast<int>(std::floor((from - burst.m_Time) / interval)));
            for (int cycle = firstCycle; cycle < burst.m_Cycles; ++cycle)
            {
                const float burstTime = burst.m_Time + interval * static_cast<float>(cycle);
                if (burstTime >= to)
                {
                    break;
                }
                if (burstTime >= from && (burst.m_Probability >= 1.0f || Random() < burst.m_Probability))
                {
                    Spawn(settings, world, burst.m_Count);
                }
            }
        }
    }

    void CParticleEmitter::Spawn(const SParticleSettings& settings, const Mat4& world, int count)
    {
        const SParticleMainModule& main = settings.m_Main;
        const int spawnCount = std::min(count, main.m_MaxParticles - static_cast<int>(m_vParticles.size()));
        const bool worldSpace = main.m_SimulationSpace == EParticleSimulationSpace::WORLD;
        const float worldScale = worldSpace ? particles::AverageScale(world) : 1.0f;
        for (int i = 0; i < spawnCount; ++i)
        {
            SParticle particle;
            particle.m_Lifetime = main.m_StartLifetime.Evaluate(Random());
            if (particle.m_Lifetime <= 0.0f)
            {
                continue;
            }
            Vec3 direction = { 0.0f, 0.0f, 1.0f };
            if (settings.m_Shape.m_Enabled)
            {
                SampleShape(settings.m_Shape, particle.m_Position, direction);
            }
            particle.m_Velocity = direction * main.m_StartSpeed.Evaluate(Random());
            particle.m_Size = main.m_StartSize.Evaluate(Random()) * worldScale;
            particle.m_Rotation = main.m_StartRotation.Evaluate(Random());
            particle.m_AngularVelocity = settings.m_RotationOverLifetime.m_AngularVelocity.Evaluate(Random());
            particle.m_StartFrame = Random();
            particle.m_Color = main.m_StartColor.Evaluate(Random());
            if (worldSpace)
            {
                particle.m_Position = particles::TransformPoint(world, particle.m_Position);
                particle.m_Velocity = particles::TransformVector(world, particle.m_Velocity);
            }
            m_vParticles.push_back(particle);
        }
    }

    void CParticleEmitter::SampleShape(const SParticleShapeModule& shape, Vec3& outPosition, Vec3& outDirection)
    {
        const float innerRadius = 1.0f - shape.m_RadiusThickness;
        switch (shape.m_Shape)
        {
            case EParticleShape::SPHERE:
            case EParticleShape::HEMISPHERE:
            {
                outDirection = RandomDirection();
                if (shape.m_Shape == EParticleShape::HEMISPHERE)
                {
                    outDirection.z = std::fabs(outDirection.z);
                }
                const float innerVolume = innerRadius * innerRadius * innerRadius;
                outPosition =
                    outDirection * (shape.m_Radius * std::cbrt(innerVolume + (1.0f - innerVolume) * Random()));
                break;
            }
            case EParticleShape::CONE:
            case EParticleShape::CIRCLE:
            {
                const float around = Random() * shape.m_Arc * DEG2RAD;
                const float innerArea = innerRadius * innerRadius;
                const float distance = std::sqrt(innerArea + (1.0f - innerArea) * Random());
                const float tilt = (shape.m_Shape == EParticleShape::CONE ? shape.m_Angle * distance : 90.0f) * DEG2RAD;
                const Vec3 radial = { std::cos(around), std::sin(around), 0.0f };
                outPosition = radial * (shape.m_Radius * distance);
                outDirection = radial * std::sin(tilt) + Vec3{ 0.0f, 0.0f, std::cos(tilt) };
                break;
            }
            case EParticleShape::BOX:
                outPosition = { Random() - 0.5f, Random() - 0.5f, Random() - 0.5f };
                outDirection = { 0.0f, 0.0f, 1.0f };
                break;
            case EParticleShape::EDGE:
                outPosition = { (Random() * 2.0f - 1.0f) * shape.m_Radius, 0.0f, 0.0f };
                outDirection = { 0.0f, 1.0f, 0.0f };
                break;
        }
        if (shape.m_RandomizeDirection > 0.0f)
        {
            const Vec3 mixed =
                outDirection * (1.0f - shape.m_RandomizeDirection) + RandomDirection() * shape.m_RandomizeDirection;
            if (mixed.length() > TIME_EPSILON)
            {
                outDirection = mixed.normalized();
            }
        }
        outPosition = particles::TransformPoint(particles::ShapeMatrix(shape), outPosition);
        outDirection = particles::TransformVector(particles::ShapeRotation(shape), outDirection);
    }
} // quark
