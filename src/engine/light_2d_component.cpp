#include "component.h"

#include "engine/json_fields.h"
#include "engine/light_2d_geometry.h"

#include <algorithm>
#include <string>

bool CLight2DComponent::AffectsLayer(int layerId) const
{
    return m_AffectsAllLayers || std::find(m_vLayerIds.begin(), m_vLayerIds.end(), layerId) != m_vLayerIds.end();
}

void CLight2DComponent::SetLayerAffected(int layerId, bool affected)
{
    if (m_AffectsAllLayers)
    {
        m_AffectsAllLayers = false;
        m_vLayerIds.clear();
        for (const quark::SSortingLayer& layer : quark::CSortingLayers::Get().GetSettings().m_vLayers)
        {
            m_vLayerIds.push_back(layer.m_Id);
        }
    }
    std::erase(m_vLayerIds, layerId);
    if (affected)
    {
        m_vLayerIds.push_back(layerId);
    }
}

void CLight2DComponent::ClampSettings()
{
    using namespace quark::lights_2d;
    m_Intensity = std::clamp(m_Intensity, 0.0f, MAX_INTENSITY);
    m_OuterRadius = std::clamp(m_OuterRadius, MIN_RADIUS, MAX_RADIUS);
    m_InnerRadius = std::clamp(m_InnerRadius, 0.0f, m_OuterRadius);
    m_OuterAngle = std::clamp(m_OuterAngle, 0.0f, MAX_ANGLE);
    m_InnerAngle = std::clamp(m_InnerAngle, 0.0f, m_OuterAngle);
    m_Falloff = std::clamp(m_Falloff, 0.0f, 1.0f);
    m_ShadowStrength = std::clamp(m_ShadowStrength, 0.0f, 1.0f);
    m_ShadowSoftness = std::clamp(m_ShadowSoftness, 0.0f, 1.0f);
    m_ShadowLength = std::clamp(m_ShadowLength, 0.0f, MAX_RADIUS);
}

void CLight2DComponent::Serialize(nlohmann::json& json) const
{
    json["light_type"] = static_cast<int>(m_Type);
    json["color"] = { m_Color.r, m_Color.g, m_Color.b, m_Color.a };
    json["intensity"] = m_Intensity;
    json["inner_radius"] = m_InnerRadius;
    json["outer_radius"] = m_OuterRadius;
    json["inner_angle"] = m_InnerAngle;
    json["outer_angle"] = m_OuterAngle;
    json["falloff"] = m_Falloff;
    json["affects_all_layers"] = m_AffectsAllLayers;
    nlohmann::json layers = nlohmann::json::array();
    for (const int layerId : m_vLayerIds)
    {
        nlohmann::json layer;
        quark::CSortingLayers::Get().WriteLayer(layer, layerId);
        layers.push_back(std::move(layer));
    }
    json["layers"] = std::move(layers);
    json["cast_shadows"] = m_CastsShadows;
    json["shadow_strength"] = m_ShadowStrength;
    json["shadow_softness"] = m_ShadowSoftness;
    json["shadow_length"] = m_ShadowLength;
}

void CLight2DComponent::Deserialize(const nlohmann::json& json)
{
    using namespace quark::json_fields;
    int type = static_cast<int>(m_Type);
    Read(json, "light_type", type);
    m_Type = static_cast<ELight2DType>(std::clamp(type, 0, static_cast<int>(ELight2DType::DIRECTIONAL)));
    Read(json, "color", m_Color);
    Read(json, "intensity", m_Intensity);
    Read(json, "inner_radius", m_InnerRadius);
    Read(json, "outer_radius", m_OuterRadius);
    Read(json, "inner_angle", m_InnerAngle);
    Read(json, "outer_angle", m_OuterAngle);
    Read(json, "falloff", m_Falloff);
    Read(json, "affects_all_layers", m_AffectsAllLayers);
    if (const auto it = json.find("layers"); it != json.end() && it->is_array())
    {
        m_vLayerIds.clear();
        for (const nlohmann::json& layer : *it)
        {
            if (layer.is_object())
            {
                m_vLayerIds.push_back(quark::CSortingLayers::Get().ReadLayer(layer));
            }
        }
    }
    Read(json, "cast_shadows", m_CastsShadows);
    Read(json, "shadow_strength", m_ShadowStrength);
    Read(json, "shadow_softness", m_ShadowSoftness);
    Read(json, "shadow_length", m_ShadowLength);
    ClampSettings();
}
