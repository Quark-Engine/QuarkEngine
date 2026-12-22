#ifndef __ENGINE_FOG_SETTINGS_H__
#define __ENGINE_FOG_SETTINGS_H__

#include "QuarkCore/QuarkCore.hpp"
#include "nlohmann/json.hpp"

namespace quark
{
    enum class EFogType : int
    {
        LINEAR = 0,
        EXPONENTIAL = 1,
        EXPONENTIAL_SQUARED = 2
    };

    struct SFogSettings
    {
        bool m_Enabled = false;
        Color m_Color = { 128, 128, 128, 255 };
        EFogType m_Type = EFogType::EXPONENTIAL_SQUARED;
        float m_Density = 0.01f;
        float m_Start = 0.0f;
        float m_End = 300.0f;

        SFog3D GetRendererFog() const;
        void Sanitize();
        void Serialize(nlohmann::json& json) const;
        void Deserialize(const nlohmann::json& json);
        bool IsSame(const SFogSettings& other) const;
    };

    namespace fog
    {
        constexpr float MAX_DENSITY = 1.0f;
        constexpr float MAX_DISTANCE = 100000.0f;
    } // fog
} // quark

#endif // __ENGINE_FOG_SETTINGS_H__
