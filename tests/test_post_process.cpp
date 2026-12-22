#include "component.h"
#include "engine/post_process_settings.h"
#include "test_harness.h"

#include <cmath>
#include <limits>

namespace
{
    bool Near(float left, float right)
    {
        return std::fabs(left - right) < 0.001f;
    }
} // anonymous

TEST(PostProcess, DefaultSettingsHaveNoEffect)
{
    quark::SPostProcessSettings settings;
    settings.m_Enabled = true;
    CHECK(!settings.HasEffects());
    const quark::SPostProcessParameters parameters = quark::post_process::BuildParameters(settings);
    CHECK(parameters.m_Grade.x == 1.0f && parameters.m_Grade.y == 1.0f);
    CHECK(parameters.m_Grade.z == 1.0f && parameters.m_Grade.w == 0.0f);
    CHECK(parameters.m_WhiteBalance.x == 1.0f && parameters.m_WhiteBalance.y == 1.0f);
    CHECK(parameters.m_WhiteBalance.z == 1.0f && parameters.m_WhiteBalance.w == 0.0f);
    CHECK(parameters.m_ColorFilter.x == 1.0f && parameters.m_Vignette.w == 0.0f);
}

TEST(PostProcess, DisabledSettingsKeepTheProjectLook)
{
    quark::SPostProcessSettings settings;
    settings.m_VignetteIntensity = 1.0f;
    settings.m_ToneMapping = quark::EToneMappingMode::NEUTRAL;
    CHECK(!settings.HasEffects());
    CHECK(settings.GetToneMapping() == quark::EToneMappingMode::PROJECT);
    settings.m_Enabled = true;
    CHECK(settings.HasEffects());
    CHECK(settings.GetToneMapping() == quark::EToneMappingMode::NEUTRAL);
}

TEST(PostProcess, ToneMappingCodesMatchTheShaders)
{
    using quark::EToneMappingMode;
    using quark::post_process::GetToneMappingCode;
    CHECK(GetToneMappingCode(EToneMappingMode::PROJECT, true) == 1);
    CHECK(GetToneMappingCode(EToneMappingMode::PROJECT, false) == 0);
    CHECK(GetToneMappingCode(EToneMappingMode::NONE, true) == 0);
    CHECK(GetToneMappingCode(EToneMappingMode::ACES, false) == 1);
    CHECK(GetToneMappingCode(EToneMappingMode::NEUTRAL, false) == 2);
    CHECK(GetToneMappingCode(EToneMappingMode::REINHARD, false) == 3);
}

TEST(PostProcess, TemperatureWarmsAndCoolsTheImage)
{
    quark::SPostProcessSettings settings;
    settings.m_Temperature = 60.0f;
    const quark::SPostProcessParameters warm = quark::post_process::BuildParameters(settings);
    CHECK(warm.m_WhiteBalance.x > warm.m_WhiteBalance.z);
    settings.m_Temperature = -60.0f;
    const quark::SPostProcessParameters cold = quark::post_process::BuildParameters(settings);
    CHECK(cold.m_WhiteBalance.x < cold.m_WhiteBalance.z);
}

TEST(PostProcess, CameraSerializesSettings)
{
    CCameraComponent camera;
    camera.m_PostProcess.m_Enabled = true;
    camera.m_PostProcess.m_ToneMapping = quark::EToneMappingMode::NEUTRAL;
    camera.m_PostProcess.m_PostExposure = 1.5f;
    camera.m_PostProcess.m_HueShift = -20.0f;
    camera.m_PostProcess.m_VignetteColor = { 9, 8, 7, 255 };
    camera.m_PostProcess.m_ChromaticAberration = 0.25f;
    nlohmann::json json;
    camera.Serialize(json);

    CCameraComponent loaded;
    loaded.Deserialize(json);
    CHECK(loaded.m_PostProcess.m_Enabled);
    CHECK(loaded.m_PostProcess.m_ToneMapping == quark::EToneMappingMode::NEUTRAL);
    CHECK(Near(loaded.m_PostProcess.m_PostExposure, 1.5f));
    CHECK(Near(loaded.m_PostProcess.m_HueShift, -20.0f));
    CHECK(loaded.m_PostProcess.m_VignetteColor.r == 9 && loaded.m_PostProcess.m_VignetteColor.b == 7);
    CHECK(Near(loaded.m_PostProcess.m_ChromaticAberration, 0.25f));

    CCameraComponent legacy;
    legacy.Deserialize(nlohmann::json{ { "field_of_view", 70.0f } });
    CHECK(!legacy.m_PostProcess.m_Enabled && !legacy.m_PostProcess.HasEffects());
}

TEST(PostProcess, SanitizeClampsBrokenValues)
{
    quark::SPostProcessSettings settings;
    settings.m_Contrast = std::numeric_limits<float>::quiet_NaN();
    settings.m_PostExposure = 500.0f;
    settings.m_VignetteSmoothness = 0.0f;
    settings.m_ToneMapping = static_cast<quark::EToneMappingMode>(42);
    settings.Sanitize();
    CHECK(settings.m_Contrast == 0.0f);
    CHECK(Near(settings.m_PostExposure, 10.0f));
    CHECK(settings.m_VignetteSmoothness > 0.0f);
    CHECK(settings.m_ToneMapping == quark::EToneMappingMode::PROJECT);
}
