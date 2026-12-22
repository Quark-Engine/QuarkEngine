#ifndef __ENGINE_PARTICLE_SETTINGS_H__
#define __ENGINE_PARTICLE_SETTINGS_H__

#include "QuarkCore/QuarkCore.hpp"
#include "engine/sorting_layers.h"

#include <string>
#include <vector>

namespace quark
{
    enum class EParticleSimulationSpace : int
    {
        LOCAL = 0,
        WORLD = 1
    };

    enum class EParticleShape : int
    {
        SPHERE = 0,
        HEMISPHERE = 1,
        CONE = 2,
        BOX = 3,
        CIRCLE = 4,
        EDGE = 5
    };

    enum class EParticleRenderMode : int
    {
        BILLBOARD = 0,
        STRETCHED_BILLBOARD = 1,
        HORIZONTAL_BILLBOARD = 2,
        VERTICAL_BILLBOARD = 3
    };

    enum class EParticleBlendMode : int
    {
        ALPHA = 0,
        ADDITIVE = 1
    };

    enum class EParticleSortMode : int
    {
        NONE = 0,
        BY_DISTANCE = 1,
        OLDEST_IN_FRONT = 2,
        YOUNGEST_IN_FRONT = 3
    };

    struct SParticleRange
    {
        float m_Min = 0.0f;
        float m_Max = 0.0f;
        bool m_Random = false;

        SParticleRange() = default;
        explicit SParticleRange(float value) : m_Min(value), m_Max(value)
        {
        }
        SParticleRange(float minValue, float maxValue) : m_Min(minValue), m_Max(maxValue), m_Random(true)
        {
        }

        float Evaluate(float factor) const
        {
            return m_Random ? m_Min + (m_Max - m_Min) * factor : m_Min;
        }
        void SetConstant(float value)
        {
            m_Min = value;
            m_Max = value;
            m_Random = false;
        }
    };

    struct SParticleColorRange
    {
        Color m_Min = { 255, 255, 255, 255 };
        Color m_Max = { 255, 255, 255, 255 };
        bool m_Random = false;

        Color Evaluate(float factor) const;
    };

    struct SParticleColorKey
    {
        float m_Time = 0.0f;
        Color m_Color = { 255, 255, 255, 255 };
    };

    struct SParticleCurveKey
    {
        float m_Time = 0.0f;
        float m_Value = 1.0f;
    };

    struct SParticleCurve
    {
        std::vector<SParticleCurveKey> m_vKeys;
        float m_Multiplier = 1.0f;
        bool m_Smooth = false;

        float Evaluate(float time) const;
    };

    struct SParticleBurst
    {
        float m_Time = 0.0f;
        int m_Count = 30;
        int m_Cycles = 1;
        float m_Interval = 0.01f;
        float m_Probability = 1.0f;
    };

    struct SParticleMainModule
    {
        float m_Duration = 5.0f;
        bool m_Loop = true;
        bool m_Prewarm = false;
        SParticleRange m_StartDelay;
        SParticleRange m_StartLifetime{ 5.0f };
        SParticleRange m_StartSpeed{ 5.0f };
        SParticleRange m_StartSize{ 1.0f };
        SParticleRange m_StartRotation;
        SParticleColorRange m_StartColor;
        float m_GravityModifier = 0.0f;
        EParticleSimulationSpace m_SimulationSpace = EParticleSimulationSpace::LOCAL;
        float m_SimulationSpeed = 1.0f;
        bool m_PlayOnAwake = true;
        int m_MaxParticles = 1000;
        bool m_AutoRandomSeed = true;
        int m_RandomSeed = 1;
    };

    struct SParticleEmissionModule
    {
        bool m_Enabled = true;
        float m_RateOverTime = 10.0f;
        float m_RateOverDistance = 0.0f;
        std::vector<SParticleBurst> m_vBursts;
    };

    struct SParticleShapeModule
    {
        bool m_Enabled = true;
        EParticleShape m_Shape = EParticleShape::CONE;
        float m_Angle = 25.0f;
        float m_Radius = 1.0f;
        float m_RadiusThickness = 1.0f;
        float m_Arc = 360.0f;
        Vec3 m_Position = { 0.0f, 0.0f, 0.0f };
        Vec3 m_Rotation = { 0.0f, 0.0f, 0.0f };
        Vec3 m_Scale = { 1.0f, 1.0f, 1.0f };
        float m_RandomizeDirection = 0.0f;
    };

    struct SParticleVelocityModule
    {
        bool m_Enabled = false;
        Vec3 m_Linear = { 0.0f, 0.0f, 0.0f };
        EParticleSimulationSpace m_Space = EParticleSimulationSpace::LOCAL;
        float m_Drag = 0.0f;
        SParticleCurve m_SpeedModifier{ { { 0.0f, 1.0f }, { 1.0f, 1.0f } } };
    };

    struct SParticleColorModule
    {
        bool m_Enabled = false;
        std::vector<SParticleColorKey> m_vKeys = { { 0.0f, { 255, 255, 255, 255 } }, { 1.0f, { 255, 255, 255, 0 } } };
    };

    struct SParticleSizeModule
    {
        bool m_Enabled = false;
        SParticleCurve m_Curve{ { { 0.0f, 0.0f }, { 1.0f, 1.0f } } };
    };

    struct SParticleRotationModule
    {
        bool m_Enabled = false;
        SParticleRange m_AngularVelocity{ 45.0f };
    };

    struct SParticleSheetModule
    {
        bool m_Enabled = false;
        int m_TilesX = 1;
        int m_TilesY = 1;
        float m_Cycles = 1.0f;
        bool m_RandomStartFrame = false;
    };

    struct SParticleRendererModule
    {
        bool m_Enabled = true;
        EParticleRenderMode m_RenderMode = EParticleRenderMode::BILLBOARD;
        std::string m_Texture;
        EParticleBlendMode m_BlendMode = EParticleBlendMode::ALPHA;
        EParticleSortMode m_SortMode = EParticleSortMode::BY_DISTANCE;
        float m_LengthScale = 2.0f;
        float m_SpeedScale = 0.0f;
        int m_SortingLayerId = DEFAULT_SORTING_LAYER_ID;
        int m_OrderInLayer = 0;
    };

    struct SParticleSettings
    {
        SParticleMainModule m_Main;
        SParticleEmissionModule m_Emission;
        SParticleShapeModule m_Shape;
        SParticleVelocityModule m_Velocity;
        SParticleColorModule m_ColorOverLifetime;
        SParticleSizeModule m_SizeOverLifetime;
        SParticleRotationModule m_RotationOverLifetime;
        SParticleSheetModule m_TextureSheet;
        SParticleRendererModule m_Renderer;
    };

    namespace particles
    {
        constexpr int MAX_PARTICLE_LIMIT = 100000;
        constexpr int MAX_KEY_COUNT = 8;
        constexpr int MAX_BURST_COUNT = 8;
        constexpr int MAX_BURST_CYCLES = 10000;
        constexpr int MAX_SHEET_TILES = 64;
        constexpr float MIN_DURATION = 0.05f;
        constexpr float MAX_DURATION = 100000.0f;
        constexpr float MAX_LIFETIME = 100000.0f;
        constexpr float MAX_RATE = 100000.0f;
        constexpr float MAX_SIMULATION_SPEED = 100.0f;
        constexpr float MIN_BURST_INTERVAL = 0.01f;
        constexpr float VALUE_LIMIT = 1000000.0f;

        Color LerpColor(const Color& from, const Color& to, float factor);
        Color MultiplyColor(const Color& first, const Color& second);
        Color EvaluateGradient(const std::vector<SParticleColorKey>& vKeys, float time);
        void Sanitize(SParticleSettings& settings);
    } // particles
} // quark

#endif // __ENGINE_PARTICLE_SETTINGS_H__
