#include "engine/particle_settings.h"

#include <algorithm>
#include <cmath>

namespace quark
{
    namespace
    {
        constexpr float MIN_KEY_SPAN = 0.00001f;

        unsigned char LerpChannel(unsigned char from, unsigned char to, float factor)
        {
            const float value = static_cast<float>(from) + (static_cast<float>(to) - static_cast<float>(from)) * factor;
            return static_cast<unsigned char>(std::clamp(std::lround(value), 0l, 255l));
        }

        unsigned char MultiplyChannel(unsigned char first, unsigned char second)
        {
            return static_cast<unsigned char>((static_cast<int>(first) * static_cast<int>(second) + 127) / 255);
        }

        void ClampFinite(float& value, float minValue, float maxValue, float fallback)
        {
            value = std::isfinite(value) ? std::clamp(value, minValue, maxValue) : fallback;
        }

        void ClampVector(Vec3& value, float fallback)
        {
            ClampFinite(value.x, -particles::VALUE_LIMIT, particles::VALUE_LIMIT, fallback);
            ClampFinite(value.y, -particles::VALUE_LIMIT, particles::VALUE_LIMIT, fallback);
            ClampFinite(value.z, -particles::VALUE_LIMIT, particles::VALUE_LIMIT, fallback);
        }

        void ClampRange(SParticleRange& range, float minValue, float maxValue)
        {
            ClampFinite(range.m_Min, minValue, maxValue, std::max(0.0f, minValue));
            ClampFinite(range.m_Max, minValue, maxValue, range.m_Min);
        }

        template <typename TKey> void SanitizeKeys(std::vector<TKey>& vKeys)
        {
            if (vKeys.empty())
            {
                vKeys.emplace_back();
            }
            if (vKeys.size() > static_cast<size_t>(particles::MAX_KEY_COUNT))
            {
                vKeys.resize(static_cast<size_t>(particles::MAX_KEY_COUNT));
            }
            for (TKey& key : vKeys)
            {
                ClampFinite(key.m_Time, 0.0f, 1.0f, 0.0f);
            }
            std::stable_sort(vKeys.begin(), vKeys.end(),
                             [](const TKey& left, const TKey& right)
                             {
                                 return left.m_Time < right.m_Time;
                             });
        }

        template <typename TKey, typename TLerp>
        auto EvaluateKeys(const std::vector<TKey>& vKeys, float time, TLerp pfnLerp)
        {
            if (time <= vKeys.front().m_Time)
            {
                return pfnLerp(vKeys.front(), vKeys.front(), 0.0f);
            }
            for (size_t i = 1; i < vKeys.size(); ++i)
            {
                if (time <= vKeys[i].m_Time)
                {
                    const float span = vKeys[i].m_Time - vKeys[i - 1].m_Time;
                    const float factor = span > MIN_KEY_SPAN ? (time - vKeys[i - 1].m_Time) / span : 1.0f;
                    return pfnLerp(vKeys[i - 1], vKeys[i], factor);
                }
            }
            return pfnLerp(vKeys.back(), vKeys.back(), 0.0f);
        }

        float SegmentSlope(const std::vector<SParticleCurveKey>& vKeys, size_t index)
        {
            const float span = vKeys[index + 1].m_Time - vKeys[index].m_Time;
            return span > MIN_KEY_SPAN ? (vKeys[index + 1].m_Value - vKeys[index].m_Value) / span : 0.0f;
        }

        float KeySlope(const std::vector<SParticleCurveKey>& vKeys, size_t index)
        {
            if (index == 0 || index + 1 >= vKeys.size())
            {
                return 0.0f;
            }
            const float before = SegmentSlope(vKeys, index - 1);
            const float after = SegmentSlope(vKeys, index);
            return before * after > 0.0f ? 2.0f * before * after / (before + after) : 0.0f;
        }

        void SanitizeCurve(SParticleCurve& curve)
        {
            SanitizeKeys(curve.m_vKeys);
            for (SParticleCurveKey& key : curve.m_vKeys)
            {
                ClampFinite(key.m_Value, 0.0f, 1.0f, 1.0f);
            }
            ClampFinite(curve.m_Multiplier, 0.0f, particles::VALUE_LIMIT, 1.0f);
        }
    } // anonymous

    float SParticleCurve::Evaluate(float time) const
    {
        if (m_vKeys.empty())
        {
            return m_Multiplier;
        }
        const auto next = std::find_if(m_vKeys.begin(), m_vKeys.end(),
                                       [time](const SParticleCurveKey& key)
                                       {
                                           return time <= key.m_Time;
                                       });
        if (next == m_vKeys.begin() || next == m_vKeys.end())
        {
            return (next == m_vKeys.end() ? m_vKeys.back() : m_vKeys.front()).m_Value * m_Multiplier;
        }
        const size_t index = static_cast<size_t>(next - m_vKeys.begin());
        const SParticleCurveKey& from = m_vKeys[index - 1];
        const SParticleCurveKey& to = m_vKeys[index];
        const float span = to.m_Time - from.m_Time;
        if (span <= MIN_KEY_SPAN)
        {
            return to.m_Value * m_Multiplier;
        }
        const float factor = (time - from.m_Time) / span;
        if (!m_Smooth)
        {
            return (from.m_Value + (to.m_Value - from.m_Value) * factor) * m_Multiplier;
        }
        const float squared = factor * factor;
        const float cubed = squared * factor;
        const float value = from.m_Value * (2.0f * cubed - 3.0f * squared + 1.0f) +
            to.m_Value * (3.0f * squared - 2.0f * cubed) +
            KeySlope(m_vKeys, index - 1) * span * (cubed - 2.0f * squared + factor) +
            KeySlope(m_vKeys, index) * span * (cubed - squared);
        return value * m_Multiplier;
    }

    Color SParticleColorRange::Evaluate(float factor) const
    {
        return m_Random ? particles::LerpColor(m_Min, m_Max, factor) : m_Min;
    }

    namespace particles
    {
        Color LerpColor(const Color& from, const Color& to, float factor)
        {
            return { LerpChannel(from.r, to.r, factor), LerpChannel(from.g, to.g, factor),
                     LerpChannel(from.b, to.b, factor), LerpChannel(from.a, to.a, factor) };
        }

        Color MultiplyColor(const Color& first, const Color& second)
        {
            return { MultiplyChannel(first.r, second.r), MultiplyChannel(first.g, second.g),
                     MultiplyChannel(first.b, second.b), MultiplyChannel(first.a, second.a) };
        }

        Color EvaluateGradient(const std::vector<SParticleColorKey>& vKeys, float time)
        {
            if (vKeys.empty())
            {
                return { 255, 255, 255, 255 };
            }
            return EvaluateKeys(vKeys, time,
                                [](const SParticleColorKey& from, const SParticleColorKey& to, float factor)
                                {
                                    return LerpColor(from.m_Color, to.m_Color, factor);
                                });
        }

        void Sanitize(SParticleSettings& settings)
        {
            SParticleMainModule& main = settings.m_Main;
            ClampFinite(main.m_Duration, MIN_DURATION, MAX_DURATION, 5.0f);
            ClampRange(main.m_StartDelay, 0.0f, MAX_LIFETIME);
            ClampRange(main.m_StartLifetime, 0.0f, MAX_LIFETIME);
            ClampRange(main.m_StartSpeed, -VALUE_LIMIT, VALUE_LIMIT);
            ClampRange(main.m_StartSize, 0.0f, VALUE_LIMIT);
            ClampRange(main.m_StartRotation, -VALUE_LIMIT, VALUE_LIMIT);
            ClampFinite(main.m_GravityModifier, -VALUE_LIMIT, VALUE_LIMIT, 0.0f);
            ClampFinite(main.m_SimulationSpeed, 0.0f, MAX_SIMULATION_SPEED, 1.0f);
            main.m_MaxParticles = std::clamp(main.m_MaxParticles, 0, MAX_PARTICLE_LIMIT);

            SParticleEmissionModule& emission = settings.m_Emission;
            ClampFinite(emission.m_RateOverTime, 0.0f, MAX_RATE, 0.0f);
            ClampFinite(emission.m_RateOverDistance, 0.0f, MAX_RATE, 0.0f);
            if (emission.m_vBursts.size() > static_cast<size_t>(MAX_BURST_COUNT))
            {
                emission.m_vBursts.resize(static_cast<size_t>(MAX_BURST_COUNT));
            }
            for (SParticleBurst& burst : emission.m_vBursts)
            {
                ClampFinite(burst.m_Time, 0.0f, MAX_DURATION, 0.0f);
                burst.m_Count = std::clamp(burst.m_Count, 0, MAX_PARTICLE_LIMIT);
                burst.m_Cycles = std::clamp(burst.m_Cycles, 1, MAX_BURST_CYCLES);
                ClampFinite(burst.m_Interval, MIN_BURST_INTERVAL, MAX_DURATION, MIN_BURST_INTERVAL);
                ClampFinite(burst.m_Probability, 0.0f, 1.0f, 1.0f);
            }

            SParticleShapeModule& shape = settings.m_Shape;
            ClampFinite(shape.m_Angle, 0.0f, 90.0f, 25.0f);
            ClampFinite(shape.m_Radius, 0.0f, VALUE_LIMIT, 1.0f);
            ClampFinite(shape.m_RadiusThickness, 0.0f, 1.0f, 1.0f);
            ClampFinite(shape.m_Arc, 0.0f, 360.0f, 360.0f);
            ClampFinite(shape.m_RandomizeDirection, 0.0f, 1.0f, 0.0f);
            ClampVector(shape.m_Position, 0.0f);
            ClampVector(shape.m_Rotation, 0.0f);
            ClampVector(shape.m_Scale, 1.0f);

            ClampVector(settings.m_Velocity.m_Linear, 0.0f);
            ClampFinite(settings.m_Velocity.m_Drag, 0.0f, VALUE_LIMIT, 0.0f);
            SanitizeKeys(settings.m_ColorOverLifetime.m_vKeys);
            SanitizeCurve(settings.m_SizeOverLifetime.m_Curve);
            SanitizeCurve(settings.m_Velocity.m_SpeedModifier);
            ClampRange(settings.m_RotationOverLifetime.m_AngularVelocity, -VALUE_LIMIT, VALUE_LIMIT);

            SParticleSheetModule& sheet = settings.m_TextureSheet;
            sheet.m_TilesX = std::clamp(sheet.m_TilesX, 1, MAX_SHEET_TILES);
            sheet.m_TilesY = std::clamp(sheet.m_TilesY, 1, MAX_SHEET_TILES);
            ClampFinite(sheet.m_Cycles, 0.0f, MAX_RATE, 1.0f);
            ClampFinite(settings.m_Renderer.m_LengthScale, 0.0f, VALUE_LIMIT, 2.0f);
            ClampFinite(settings.m_Renderer.m_SpeedScale, 0.0f, VALUE_LIMIT, 0.0f);
        }
    } // particles
} // quark
