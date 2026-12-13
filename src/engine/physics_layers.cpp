#include "engine/physics_layers.h"

namespace quark::physics
{
    namespace
    {
        const char* const A_BUILTIN_LAYER_NAMES[FIRST_USER_LAYER] = { "Default", "TransparentFX", "Ignore Raycast",
                                                                      "",        "Water",         "UI" };
    } // anonymous

    SPhysicsLayerSettings::SPhysicsLayerSettings()
    {
        for (int layer = 0; layer < FIRST_USER_LAYER; ++layer)
        {
            m_aNames[static_cast<size_t>(layer)] = A_BUILTIN_LAYER_NAMES[layer];
        }
        m_aCollisionMasks.fill(ALL_LAYERS);
    }

    bool SPhysicsLayerSettings::IsValidLayer(int layer)
    {
        return layer >= 0 && layer < LAYER_COUNT;
    }

    bool SPhysicsLayerSettings::IsBuiltinLayer(int layer)
    {
        return layer >= 0 && layer < FIRST_USER_LAYER && A_BUILTIN_LAYER_NAMES[layer][0] != '\0';
    }

    bool SPhysicsLayerSettings::CanCollide(int layerA, int layerB) const
    {
        if (!IsValidLayer(layerA) || !IsValidLayer(layerB))
        {
            return true;
        }
        return (m_aCollisionMasks[static_cast<size_t>(layerA)] >> layerB & 1u) != 0;
    }

    void SPhysicsLayerSettings::SetCollision(int layerA, int layerB, bool collide)
    {
        if (!IsValidLayer(layerA) || !IsValidLayer(layerB))
        {
            return;
        }
        const std::uint32_t bitA = 1u << layerA;
        const std::uint32_t bitB = 1u << layerB;
        std::uint32_t& maskA = m_aCollisionMasks[static_cast<size_t>(layerA)];
        std::uint32_t& maskB = m_aCollisionMasks[static_cast<size_t>(layerB)];
        maskA = collide ? (maskA | bitB) : (maskA & ~bitB);
        maskB = collide ? (maskB | bitA) : (maskB & ~bitA);
    }

    int SPhysicsLayerSettings::NameToLayer(const std::string& name) const
    {
        if (name.empty())
        {
            return -1;
        }
        for (int layer = 0; layer < LAYER_COUNT; ++layer)
        {
            if (m_aNames[static_cast<size_t>(layer)] == name)
            {
                return layer;
            }
        }
        return -1;
    }

    std::string SPhysicsLayerSettings::LayerToName(int layer) const
    {
        return IsValidLayer(layer) ? m_aNames[static_cast<size_t>(layer)] : std::string();
    }

    nlohmann::json SPhysicsLayerSettings::ToJson() const
    {
        nlohmann::json names = nlohmann::json::array();
        nlohmann::json masks = nlohmann::json::array();
        for (int layer = 0; layer < LAYER_COUNT; ++layer)
        {
            names.push_back(m_aNames[static_cast<size_t>(layer)]);
            masks.push_back(m_aCollisionMasks[static_cast<size_t>(layer)]);
        }
        return nlohmann::json{ { "names", std::move(names) }, { "collision_masks", std::move(masks) } };
    }

    void SPhysicsLayerSettings::FromJson(const nlohmann::json& json)
    {
        *this = SPhysicsLayerSettings();
        if (!json.is_object())
        {
            return;
        }
        if (json.contains("names") && json["names"].is_array())
        {
            const nlohmann::json& names = json["names"];
            for (int layer = 0; layer < LAYER_COUNT && layer < static_cast<int>(names.size()); ++layer)
            {
                if (!IsBuiltinLayer(layer) && names[static_cast<size_t>(layer)].is_string())
                {
                    m_aNames[static_cast<size_t>(layer)] = names[static_cast<size_t>(layer)].get<std::string>();
                }
            }
        }
        if (json.contains("collision_masks") && json["collision_masks"].is_array())
        {
            const nlohmann::json& masks = json["collision_masks"];
            for (int layer = 0; layer < LAYER_COUNT && layer < static_cast<int>(masks.size()); ++layer)
            {
                if (masks[static_cast<size_t>(layer)].is_number_unsigned())
                {
                    m_aCollisionMasks[static_cast<size_t>(layer)] =
                        masks[static_cast<size_t>(layer)].get<std::uint32_t>();
                }
            }
        }
        for (int layerA = 0; layerA < LAYER_COUNT; ++layerA)
        {
            for (int layerB = layerA + 1; layerB < LAYER_COUNT; ++layerB)
            {
                SetCollision(layerA, layerB, CanCollide(layerA, layerB) && CanCollide(layerB, layerA));
            }
        }
    }
} // quark::physics
