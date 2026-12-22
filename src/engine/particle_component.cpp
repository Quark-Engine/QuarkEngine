#include "component.h"

#include "engine/particle_emitter.h"
#include "engine/particle_settings.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace
{
    nlohmann::json ToJson(const Vec3& value)
    {
        return { value.x, value.y, value.z };
    }

    nlohmann::json ToJson(const Color& value)
    {
        return { value.r, value.g, value.b, value.a };
    }

    nlohmann::json ToJson(const quark::SParticleRange& value)
    {
        return { { "min", value.m_Min }, { "max", value.m_Max }, { "random", value.m_Random } };
    }

    nlohmann::json ToJson(const quark::SParticleColorRange& value)
    {
        return { { "min", ToJson(value.m_Min) }, { "max", ToJson(value.m_Max) }, { "random", value.m_Random } };
    }

    template <typename TEnum> int ToJsonEnum(TEnum value)
    {
        return static_cast<int>(value);
    }

    const nlohmann::json& FindObject(const nlohmann::json& json, const char* pKey)
    {
        static const nlohmann::json s_Empty = nlohmann::json::object();
        const auto it = json.find(pKey);
        return it != json.end() && it->is_object() ? *it : s_Empty;
    }

    void Read(const nlohmann::json& json, const char* pKey, float& outValue)
    {
        if (const auto it = json.find(pKey); it != json.end() && it->is_number())
        {
            outValue = it->get<float>();
        }
    }

    void Read(const nlohmann::json& json, const char* pKey, int& outValue)
    {
        if (const auto it = json.find(pKey); it != json.end() && it->is_number())
        {
            outValue = it->get<int>();
        }
    }

    void Read(const nlohmann::json& json, const char* pKey, bool& outValue)
    {
        if (const auto it = json.find(pKey); it != json.end() && it->is_boolean())
        {
            outValue = it->get<bool>();
        }
    }

    void Read(const nlohmann::json& json, const char* pKey, std::string& outValue)
    {
        if (const auto it = json.find(pKey); it != json.end() && it->is_string())
        {
            outValue = it->get<std::string>();
        }
    }

    bool IsNumberArray(const nlohmann::json& json, size_t size)
    {
        return json.is_array() && json.size() == size &&
            std::all_of(json.begin(), json.end(),
                        [](const nlohmann::json& element)
                        {
                            return element.is_number();
                        });
    }

    void Read(const nlohmann::json& json, const char* pKey, Vec3& outValue)
    {
        if (const auto it = json.find(pKey); it != json.end() && IsNumberArray(*it, 3))
        {
            outValue = { (*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>() };
        }
    }

    void Read(const nlohmann::json& json, const char* pKey, Color& outValue)
    {
        if (const auto it = json.find(pKey); it != json.end() && IsNumberArray(*it, 4))
        {
            const auto channel = [&it](size_t index)
            {
                return static_cast<unsigned char>(std::clamp((*it)[index].get<int>(), 0, 255));
            };
            outValue = { channel(0), channel(1), channel(2), channel(3) };
        }
    }

    template <typename TRange>
        requires requires(TRange range) { range.m_Random; }
    void Read(const nlohmann::json& json, const char* pKey, TRange& outValue)
    {
        const nlohmann::json& range = FindObject(json, pKey);
        Read(range, "min", outValue.m_Min);
        Read(range, "max", outValue.m_Max);
        Read(range, "random", outValue.m_Random);
    }

    template <typename TEnum> void ReadEnum(const nlohmann::json& json, const char* pKey, TEnum last, TEnum& outValue)
    {
        int value = static_cast<int>(outValue);
        Read(json, pKey, value);
        if (value >= 0 && value <= static_cast<int>(last))
        {
            outValue = static_cast<TEnum>(value);
        }
    }

    template <typename TItem, typename TRead>
    void ReadArray(const nlohmann::json& json, const char* pKey, std::vector<TItem>& vOutItems, TRead pfnRead)
    {
        const auto it = json.find(pKey);
        if (it == json.end() || !it->is_array())
        {
            return;
        }
        vOutItems.clear();
        for (const nlohmann::json& element : *it)
        {
            if (element.is_object())
            {
                TItem item;
                pfnRead(element, item);
                vOutItems.push_back(item);
            }
        }
    }

    nlohmann::json ToJson(const quark::SParticleMainModule& main)
    {
        return { { "duration", main.m_Duration },
                 { "loop", main.m_Loop },
                 { "prewarm", main.m_Prewarm },
                 { "start_delay", ToJson(main.m_StartDelay) },
                 { "start_lifetime", ToJson(main.m_StartLifetime) },
                 { "start_speed", ToJson(main.m_StartSpeed) },
                 { "start_size", ToJson(main.m_StartSize) },
                 { "start_rotation", ToJson(main.m_StartRotation) },
                 { "start_color", ToJson(main.m_StartColor) },
                 { "gravity_modifier", main.m_GravityModifier },
                 { "simulation_space", ToJsonEnum(main.m_SimulationSpace) },
                 { "simulation_speed", main.m_SimulationSpeed },
                 { "play_on_awake", main.m_PlayOnAwake },
                 { "max_particles", main.m_MaxParticles },
                 { "auto_random_seed", main.m_AutoRandomSeed },
                 { "random_seed", main.m_RandomSeed } };
    }

    nlohmann::json ToJson(const quark::SParticleEmissionModule& emission)
    {
        nlohmann::json bursts = nlohmann::json::array();
        for (const quark::SParticleBurst& burst : emission.m_vBursts)
        {
            bursts.push_back({ { "time", burst.m_Time },
                               { "count", burst.m_Count },
                               { "cycles", burst.m_Cycles },
                               { "interval", burst.m_Interval },
                               { "probability", burst.m_Probability } });
        }
        return { { "enabled", emission.m_Enabled },
                 { "rate_over_time", emission.m_RateOverTime },
                 { "rate_over_distance", emission.m_RateOverDistance },
                 { "bursts", std::move(bursts) } };
    }

    nlohmann::json ToJson(const quark::SParticleShapeModule& shape)
    {
        return { { "enabled", shape.m_Enabled },
                 { "shape", ToJsonEnum(shape.m_Shape) },
                 { "angle", shape.m_Angle },
                 { "radius", shape.m_Radius },
                 { "radius_thickness", shape.m_RadiusThickness },
                 { "arc", shape.m_Arc },
                 { "position", ToJson(shape.m_Position) },
                 { "rotation", ToJson(shape.m_Rotation) },
                 { "scale", ToJson(shape.m_Scale) },
                 { "randomize_direction", shape.m_RandomizeDirection } };
    }

    nlohmann::json ToJson(const quark::SParticleColorModule& color)
    {
        nlohmann::json keys = nlohmann::json::array();
        for (const quark::SParticleColorKey& key : color.m_vKeys)
        {
            keys.push_back({ { "time", key.m_Time }, { "color", ToJson(key.m_Color) } });
        }
        return { { "enabled", color.m_Enabled }, { "keys", std::move(keys) } };
    }

    nlohmann::json ToJson(const quark::SParticleCurve& curve)
    {
        nlohmann::json keys = nlohmann::json::array();
        for (const quark::SParticleCurveKey& key : curve.m_vKeys)
        {
            keys.push_back({ { "time", key.m_Time }, { "value", key.m_Value } });
        }
        return { { "keys", std::move(keys) }, { "multiplier", curve.m_Multiplier }, { "smooth", curve.m_Smooth } };
    }

    void ReadCurve(const nlohmann::json& json, quark::SParticleCurve& curve)
    {
        ReadArray(json, "keys", curve.m_vKeys,
                  [](const nlohmann::json& element, quark::SParticleCurveKey& key)
                  {
                      Read(element, "time", key.m_Time);
                      Read(element, "value", key.m_Value);
                  });
        Read(json, "multiplier", curve.m_Multiplier);
        Read(json, "smooth", curve.m_Smooth);
    }

    nlohmann::json ToJson(const quark::SParticleRendererModule& renderer)
    {
        nlohmann::json json = { { "enabled", renderer.m_Enabled },
                                { "render_mode", ToJsonEnum(renderer.m_RenderMode) },
                                { "texture", renderer.m_Texture },
                                { "blend_mode", ToJsonEnum(renderer.m_BlendMode) },
                                { "sort_mode", ToJsonEnum(renderer.m_SortMode) },
                                { "length_scale", renderer.m_LengthScale },
                                { "speed_scale", renderer.m_SpeedScale },
                                { "order_in_layer", renderer.m_OrderInLayer } };
        quark::CSortingLayers::Get().WriteLayer(json, renderer.m_SortingLayerId);
        return json;
    }

    void ReadMain(const nlohmann::json& json, quark::SParticleMainModule& main)
    {
        Read(json, "duration", main.m_Duration);
        Read(json, "loop", main.m_Loop);
        Read(json, "prewarm", main.m_Prewarm);
        Read(json, "start_delay", main.m_StartDelay);
        Read(json, "start_lifetime", main.m_StartLifetime);
        Read(json, "start_speed", main.m_StartSpeed);
        Read(json, "start_size", main.m_StartSize);
        Read(json, "start_rotation", main.m_StartRotation);
        Read(json, "start_color", main.m_StartColor);
        Read(json, "gravity_modifier", main.m_GravityModifier);
        ReadEnum(json, "simulation_space", quark::EParticleSimulationSpace::WORLD, main.m_SimulationSpace);
        Read(json, "simulation_speed", main.m_SimulationSpeed);
        Read(json, "play_on_awake", main.m_PlayOnAwake);
        Read(json, "max_particles", main.m_MaxParticles);
        Read(json, "auto_random_seed", main.m_AutoRandomSeed);
        Read(json, "random_seed", main.m_RandomSeed);
    }

    void ReadEmission(const nlohmann::json& json, quark::SParticleEmissionModule& emission)
    {
        Read(json, "enabled", emission.m_Enabled);
        Read(json, "rate_over_time", emission.m_RateOverTime);
        Read(json, "rate_over_distance", emission.m_RateOverDistance);
        ReadArray(json, "bursts", emission.m_vBursts,
                  [](const nlohmann::json& element, quark::SParticleBurst& burst)
                  {
                      Read(element, "time", burst.m_Time);
                      Read(element, "count", burst.m_Count);
                      Read(element, "cycles", burst.m_Cycles);
                      Read(element, "interval", burst.m_Interval);
                      Read(element, "probability", burst.m_Probability);
                  });
    }

    void ReadShape(const nlohmann::json& json, quark::SParticleShapeModule& shape)
    {
        Read(json, "enabled", shape.m_Enabled);
        ReadEnum(json, "shape", quark::EParticleShape::EDGE, shape.m_Shape);
        Read(json, "angle", shape.m_Angle);
        Read(json, "radius", shape.m_Radius);
        Read(json, "radius_thickness", shape.m_RadiusThickness);
        Read(json, "arc", shape.m_Arc);
        Read(json, "position", shape.m_Position);
        Read(json, "rotation", shape.m_Rotation);
        Read(json, "scale", shape.m_Scale);
        Read(json, "randomize_direction", shape.m_RandomizeDirection);
    }

    void ReadRenderer(const nlohmann::json& json, quark::SParticleRendererModule& renderer)
    {
        Read(json, "enabled", renderer.m_Enabled);
        ReadEnum(json, "render_mode", quark::EParticleRenderMode::VERTICAL_BILLBOARD, renderer.m_RenderMode);
        Read(json, "texture", renderer.m_Texture);
        ReadEnum(json, "blend_mode", quark::EParticleBlendMode::ADDITIVE, renderer.m_BlendMode);
        ReadEnum(json, "sort_mode", quark::EParticleSortMode::YOUNGEST_IN_FRONT, renderer.m_SortMode);
        Read(json, "length_scale", renderer.m_LengthScale);
        Read(json, "speed_scale", renderer.m_SpeedScale);
        renderer.m_SortingLayerId = quark::CSortingLayers::Get().ReadLayer(json);
        Read(json, "order_in_layer", renderer.m_OrderInLayer);
    }
} // anonymous

CParticleSystemComponent::CParticleSystemComponent() : IComponent(COMPONENT_PARTICLE_SYSTEM, "Particle System")
{
}

CParticleSystemComponent::CParticleSystemComponent(const CParticleSystemComponent& other)
    : IComponent(other), m_Settings(other.m_Settings)
{
}

CParticleSystemComponent& CParticleSystemComponent::operator=(const CParticleSystemComponent& other)
{
    if (this == &other)
    {
        return *this;
    }
    ResetEmitter();
    IComponent::operator=(other);
    m_Settings = other.m_Settings;
    return *this;
}

CParticleSystemComponent::~CParticleSystemComponent() = default;

quark::CParticleEmitter& CParticleSystemComponent::EnsureEmitter()
{
    if (!m_pEmitter)
    {
        m_pEmitter = std::make_unique<quark::CParticleEmitter>();
    }
    return *m_pEmitter;
}

void CParticleSystemComponent::ResetEmitter()
{
    m_pEmitter.reset();
}

void CParticleSystemComponent::Serialize(nlohmann::json& json) const
{
    json["main"] = ToJson(m_Settings.m_Main);
    json["emission"] = ToJson(m_Settings.m_Emission);
    json["shape"] = ToJson(m_Settings.m_Shape);
    json["velocity_over_lifetime"] = { { "enabled", m_Settings.m_Velocity.m_Enabled },
                                       { "linear", ToJson(m_Settings.m_Velocity.m_Linear) },
                                       { "space", ToJsonEnum(m_Settings.m_Velocity.m_Space) },
                                       { "drag", m_Settings.m_Velocity.m_Drag },
                                       { "speed_modifier", ToJson(m_Settings.m_Velocity.m_SpeedModifier) } };
    json["color_over_lifetime"] = ToJson(m_Settings.m_ColorOverLifetime);
    json["size_over_lifetime"] = ToJson(m_Settings.m_SizeOverLifetime.m_Curve);
    json["size_over_lifetime"]["enabled"] = m_Settings.m_SizeOverLifetime.m_Enabled;
    json["rotation_over_lifetime"] = { { "enabled", m_Settings.m_RotationOverLifetime.m_Enabled },
                                       { "angular_velocity",
                                         ToJson(m_Settings.m_RotationOverLifetime.m_AngularVelocity) } };
    json["texture_sheet"] = { { "enabled", m_Settings.m_TextureSheet.m_Enabled },
                              { "tiles_x", m_Settings.m_TextureSheet.m_TilesX },
                              { "tiles_y", m_Settings.m_TextureSheet.m_TilesY },
                              { "cycles", m_Settings.m_TextureSheet.m_Cycles },
                              { "random_start_frame", m_Settings.m_TextureSheet.m_RandomStartFrame } };
    json["renderer"] = ToJson(m_Settings.m_Renderer);
}

void CParticleSystemComponent::Deserialize(const nlohmann::json& json)
{
    ReadMain(FindObject(json, "main"), m_Settings.m_Main);
    ReadEmission(FindObject(json, "emission"), m_Settings.m_Emission);
    ReadShape(FindObject(json, "shape"), m_Settings.m_Shape);

    const nlohmann::json& velocity = FindObject(json, "velocity_over_lifetime");
    Read(velocity, "enabled", m_Settings.m_Velocity.m_Enabled);
    Read(velocity, "linear", m_Settings.m_Velocity.m_Linear);
    ReadEnum(velocity, "space", quark::EParticleSimulationSpace::WORLD, m_Settings.m_Velocity.m_Space);
    Read(velocity, "drag", m_Settings.m_Velocity.m_Drag);
    ReadCurve(FindObject(velocity, "speed_modifier"), m_Settings.m_Velocity.m_SpeedModifier);

    const nlohmann::json& color = FindObject(json, "color_over_lifetime");
    Read(color, "enabled", m_Settings.m_ColorOverLifetime.m_Enabled);
    ReadArray(color, "keys", m_Settings.m_ColorOverLifetime.m_vKeys,
              [](const nlohmann::json& element, quark::SParticleColorKey& key)
              {
                  Read(element, "time", key.m_Time);
                  Read(element, "color", key.m_Color);
              });

    const nlohmann::json& size = FindObject(json, "size_over_lifetime");
    Read(size, "enabled", m_Settings.m_SizeOverLifetime.m_Enabled);
    ReadCurve(size, m_Settings.m_SizeOverLifetime.m_Curve);

    const nlohmann::json& rotation = FindObject(json, "rotation_over_lifetime");
    Read(rotation, "enabled", m_Settings.m_RotationOverLifetime.m_Enabled);
    Read(rotation, "angular_velocity", m_Settings.m_RotationOverLifetime.m_AngularVelocity);

    const nlohmann::json& sheet = FindObject(json, "texture_sheet");
    Read(sheet, "enabled", m_Settings.m_TextureSheet.m_Enabled);
    Read(sheet, "tiles_x", m_Settings.m_TextureSheet.m_TilesX);
    Read(sheet, "tiles_y", m_Settings.m_TextureSheet.m_TilesY);
    Read(sheet, "cycles", m_Settings.m_TextureSheet.m_Cycles);
    Read(sheet, "random_start_frame", m_Settings.m_TextureSheet.m_RandomStartFrame);

    ReadRenderer(FindObject(json, "renderer"), m_Settings.m_Renderer);
    quark::particles::Sanitize(m_Settings);
}
