#include "engine/fog_settings.h"

#include "engine/json_fields.h"

#include <algorithm>
#include <cmath>

namespace quark
{
    namespace
    {
        float ClampFinite(float value, float minValue, float maxValue, float fallback)
        {
            return std::isfinite(value) ? std::clamp(value, minValue, maxValue) : fallback;
        }
    } // anonymous

    SFog3D SFogSettings::GetRendererFog() const
    {
        SFog3D result;
        if (!m_Enabled)
        {
            return result;
        }
        switch (m_Type)
        {
            case EFogType::LINEAR:
                result.m_Mode = EFogMode3D::LINEAR;
                break;
            case EFogType::EXPONENTIAL:
                result.m_Mode = EFogMode3D::EXPONENTIAL;
                break;
            case EFogType::EXPONENTIAL_SQUARED:
                result.m_Mode = EFogMode3D::EXPONENTIAL_SQUARED;
                break;
        }
        result.m_Color = m_Color;
        result.m_Density = m_Density;
        result.m_Start = m_Start;
        result.m_End = m_End;
        return result;
    }

    void SFogSettings::Sanitize()
    {
        const SFogSettings defaults;
        if (m_Type < EFogType::LINEAR || m_Type > EFogType::EXPONENTIAL_SQUARED)
        {
            m_Type = defaults.m_Type;
        }
        m_Density = ClampFinite(m_Density, 0.0f, fog::MAX_DENSITY, defaults.m_Density);
        m_Start = ClampFinite(m_Start, -fog::MAX_DISTANCE, fog::MAX_DISTANCE, defaults.m_Start);
        m_End = ClampFinite(m_End, -fog::MAX_DISTANCE, fog::MAX_DISTANCE, defaults.m_End);
    }

    void SFogSettings::Serialize(nlohmann::json& json) const
    {
        json["fog"] = m_Enabled;
        json["fog_color"] = nlohmann::json::array({ m_Color.r, m_Color.g, m_Color.b, m_Color.a });
        json["fog_mode"] = static_cast<int>(m_Type);
        json["fog_density"] = m_Density;
        json["fog_start"] = m_Start;
        json["fog_end"] = m_End;
    }

    void SFogSettings::Deserialize(const nlohmann::json& json)
    {
        json_fields::Read(json, "fog", m_Enabled);
        json_fields::Read(json, "fog_color", m_Color);
        json_fields::ReadEnum(json, "fog_mode", EFogType::EXPONENTIAL_SQUARED, m_Type);
        json_fields::Read(json, "fog_density", m_Density);
        json_fields::Read(json, "fog_start", m_Start);
        json_fields::Read(json, "fog_end", m_End);
        Sanitize();
    }

    bool SFogSettings::IsSame(const SFogSettings& other) const
    {
        return m_Enabled == other.m_Enabled && m_Color.r == other.m_Color.r && m_Color.g == other.m_Color.g &&
            m_Color.b == other.m_Color.b && m_Color.a == other.m_Color.a && m_Type == other.m_Type &&
            m_Density == other.m_Density && m_Start == other.m_Start && m_End == other.m_End;
    }
} // quark
