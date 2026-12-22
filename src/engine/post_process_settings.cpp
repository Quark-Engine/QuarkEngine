#include "engine/post_process_settings.h"

#include "engine/json_fields.h"

#include <algorithm>
#include <cmath>

namespace quark
{
    namespace
    {
        constexpr float DISPLAY_GAMMA = 2.2f;
        constexpr float ABERRATION_SCALE = 0.05f;
        constexpr float VIGNETTE_INTENSITY_SCALE = 3.0f;
        constexpr float VIGNETTE_SMOOTHNESS_SCALE = 5.0f;

        void ClampFinite(float& value, float minValue, float maxValue, float fallback)
        {
            value = std::isfinite(value) ? std::clamp(value, minValue, maxValue) : fallback;
        }

        float ToLinear(unsigned char channel)
        {
            return std::pow(static_cast<float>(channel) / 255.0f, DISPLAY_GAMMA);
        }

        Vec3 ChromaticityToLms(float x, float y)
        {
            const float scaledX = x / y;
            const float scaledZ = (1.0f - x - y) / y;
            return { 0.7328f * scaledX + 0.4296f - 0.1624f * scaledZ, -0.7036f * scaledX + 1.6975f + 0.0061f * scaledZ,
                     0.0030f * scaledX + 0.0136f + 0.9834f * scaledZ };
        }

        Vec3 ComputeWhiteBalance(float temperature, float tint)
        {
            if (temperature == 0.0f && tint == 0.0f)
            {
                return { 1.0f, 1.0f, 1.0f };
            }
            constexpr float ADJUSTMENT_RANGE = 65.0f;
            const float warmth = temperature / ADJUSTMENT_RANGE;
            const float x = 0.31271f - warmth * (warmth < 0.0f ? 0.1f : 0.05f);
            const float y = 2.87f * x - 3.0f * x * x - 0.27509507f + tint / ADJUSTMENT_RANGE * 0.05f;
            const Vec3 reference = { 0.949237f, 1.03542f, 1.08728f };
            const Vec3 target = ChromaticityToLms(x, y);
            return { reference.x / target.x, reference.y / target.y, reference.z / target.z };
        }

        bool IsWhite(const Color& color)
        {
            return color.r == 255 && color.g == 255 && color.b == 255;
        }
    } // anonymous

    bool SPostProcessSettings::HasEffects() const
    {
        return m_Enabled &&
            (m_PostExposure != 0.0f || m_Contrast != 0.0f || !IsWhite(m_ColorFilter) || m_HueShift != 0.0f ||
             m_Saturation != 0.0f || m_Temperature != 0.0f || m_Tint != 0.0f ||
             (m_VignetteIntensity > 0.0f && !IsWhite(m_VignetteColor)) || m_ChromaticAberration > 0.0f);
    }

    EToneMappingMode SPostProcessSettings::GetToneMapping() const
    {
        return m_Enabled ? m_ToneMapping : EToneMappingMode::PROJECT;
    }

    void SPostProcessSettings::Sanitize()
    {
        if (m_ToneMapping < EToneMappingMode::PROJECT || m_ToneMapping > EToneMappingMode::REINHARD)
        {
            m_ToneMapping = EToneMappingMode::PROJECT;
        }
        ClampFinite(m_PostExposure, -post_process::MAX_EXPOSURE, post_process::MAX_EXPOSURE, 0.0f);
        ClampFinite(m_HueShift, -post_process::MAX_HUE_SHIFT, post_process::MAX_HUE_SHIFT, 0.0f);
        for (float* pValue : { &m_Contrast, &m_Saturation, &m_Temperature, &m_Tint })
        {
            ClampFinite(*pValue, -post_process::MAX_ADJUSTMENT, post_process::MAX_ADJUSTMENT, 0.0f);
        }
        ClampFinite(m_VignetteIntensity, 0.0f, 1.0f, 0.0f);
        ClampFinite(m_VignetteSmoothness, post_process::MIN_VIGNETTE_SMOOTHNESS, 1.0f, 0.2f);
        ClampFinite(m_ChromaticAberration, 0.0f, 1.0f, 0.0f);
    }

    void SPostProcessSettings::Serialize(nlohmann::json& json) const
    {
        const auto toJson = [](const Color& color)
        {
            return nlohmann::json::array({ color.r, color.g, color.b, color.a });
        };
        json["post_processing"] = m_Enabled;
        json["tone_mapping"] = static_cast<int>(m_ToneMapping);
        json["post_exposure"] = m_PostExposure;
        json["contrast"] = m_Contrast;
        json["color_filter"] = toJson(m_ColorFilter);
        json["hue_shift"] = m_HueShift;
        json["saturation"] = m_Saturation;
        json["temperature"] = m_Temperature;
        json["tint"] = m_Tint;
        json["vignette_color"] = toJson(m_VignetteColor);
        json["vignette_intensity"] = m_VignetteIntensity;
        json["vignette_smoothness"] = m_VignetteSmoothness;
        json["chromatic_aberration"] = m_ChromaticAberration;
    }

    void SPostProcessSettings::Deserialize(const nlohmann::json& json)
    {
        json_fields::Read(json, "post_processing", m_Enabled);
        json_fields::ReadEnum(json, "tone_mapping", EToneMappingMode::REINHARD, m_ToneMapping);
        json_fields::Read(json, "post_exposure", m_PostExposure);
        json_fields::Read(json, "contrast", m_Contrast);
        json_fields::Read(json, "color_filter", m_ColorFilter);
        json_fields::Read(json, "hue_shift", m_HueShift);
        json_fields::Read(json, "saturation", m_Saturation);
        json_fields::Read(json, "temperature", m_Temperature);
        json_fields::Read(json, "tint", m_Tint);
        json_fields::Read(json, "vignette_color", m_VignetteColor);
        json_fields::Read(json, "vignette_intensity", m_VignetteIntensity);
        json_fields::Read(json, "vignette_smoothness", m_VignetteSmoothness);
        json_fields::Read(json, "chromatic_aberration", m_ChromaticAberration);
        Sanitize();
    }

    namespace post_process
    {
        SPostProcessParameters BuildParameters(const SPostProcessSettings& settings)
        {
            const Vec3 whiteBalance = ComputeWhiteBalance(settings.m_Temperature, settings.m_Tint);
            SPostProcessParameters parameters;
            parameters.m_Grade = { std::exp2(settings.m_PostExposure), 1.0f + settings.m_Contrast / MAX_ADJUSTMENT,
                                   1.0f + settings.m_Saturation / MAX_ADJUSTMENT, settings.m_HueShift * DEG2RAD };
            parameters.m_WhiteBalance = { whiteBalance.x, whiteBalance.y, whiteBalance.z,
                                          settings.m_ChromaticAberration * ABERRATION_SCALE };
            parameters.m_ColorFilter = { ToLinear(settings.m_ColorFilter.r), ToLinear(settings.m_ColorFilter.g),
                                         ToLinear(settings.m_ColorFilter.b),
                                         settings.m_VignetteSmoothness * VIGNETTE_SMOOTHNESS_SCALE };
            parameters.m_Vignette = { ToLinear(settings.m_VignetteColor.r), ToLinear(settings.m_VignetteColor.g),
                                      ToLinear(settings.m_VignetteColor.b),
                                      settings.m_VignetteIntensity * VIGNETTE_INTENSITY_SCALE };
            return parameters;
        }

        int GetToneMappingCode(EToneMappingMode mode, bool projectToneMapping)
        {
            if (mode == EToneMappingMode::PROJECT)
            {
                return projectToneMapping ? 1 : 0;
            }
            return static_cast<int>(mode) - static_cast<int>(EToneMappingMode::NONE);
        }
    } // post_process
} // quark
