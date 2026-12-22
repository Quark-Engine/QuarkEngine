#ifndef __ENGINE_POST_PROCESS_SETTINGS_H__
#define __ENGINE_POST_PROCESS_SETTINGS_H__

#include "QuarkCore/QuarkCore.hpp"
#include "nlohmann/json.hpp"

namespace quark
{
    enum class EToneMappingMode : int
    {
        PROJECT = 0,
        NONE = 1,
        ACES = 2,
        NEUTRAL = 3,
        REINHARD = 4
    };

    struct SPostProcessSettings
    {
        bool m_Enabled = false;
        EToneMappingMode m_ToneMapping = EToneMappingMode::PROJECT;
        float m_PostExposure = 0.0f;
        float m_Contrast = 0.0f;
        Color m_ColorFilter = { 255, 255, 255, 255 };
        float m_HueShift = 0.0f;
        float m_Saturation = 0.0f;
        float m_Temperature = 0.0f;
        float m_Tint = 0.0f;
        Color m_VignetteColor = { 0, 0, 0, 255 };
        float m_VignetteIntensity = 0.0f;
        float m_VignetteSmoothness = 0.2f;
        float m_ChromaticAberration = 0.0f;

        bool HasEffects() const;
        EToneMappingMode GetToneMapping() const;
        void Sanitize();
        void Serialize(nlohmann::json& json) const;
        void Deserialize(const nlohmann::json& json);
    };

    struct SPostProcessParameters
    {
        Vec4 m_Grade;
        Vec4 m_WhiteBalance;
        Vec4 m_ColorFilter;
        Vec4 m_Vignette;
    };

    namespace post_process
    {
        constexpr float MAX_EXPOSURE = 10.0f;
        constexpr float MAX_HUE_SHIFT = 180.0f;
        constexpr float MAX_ADJUSTMENT = 100.0f;
        constexpr float MIN_VIGNETTE_SMOOTHNESS = 0.01f;

        SPostProcessParameters BuildParameters(const SPostProcessSettings& settings);
        int GetToneMappingCode(EToneMappingMode mode, bool projectToneMapping);
    } // post_process
} // quark

#endif // __ENGINE_POST_PROCESS_SETTINGS_H__
