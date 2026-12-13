#ifndef __ENGINE_PHYSICS_LAYERS_H__
#define __ENGINE_PHYSICS_LAYERS_H__

#include "nlohmann/json.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace quark::physics
{
    constexpr int LAYER_COUNT = 32;
    constexpr int DEFAULT_LAYER = 0;
    constexpr int IGNORE_RAYCAST_LAYER = 2;
    constexpr int FIRST_USER_LAYER = 6;
    constexpr std::uint32_t ALL_LAYERS = 0xFFFFFFFFu;
    constexpr std::uint32_t DEFAULT_RAYCAST_LAYERS = ~(1u << IGNORE_RAYCAST_LAYER);

    struct SPhysicsLayerSettings
    {
        std::array<std::string, LAYER_COUNT> m_aNames;
        std::array<std::uint32_t, LAYER_COUNT> m_aCollisionMasks;

        SPhysicsLayerSettings();

        static bool IsValidLayer(int layer);
        static bool IsBuiltinLayer(int layer);

        bool CanCollide(int layerA, int layerB) const;
        void SetCollision(int layerA, int layerB, bool collide);
        int NameToLayer(const std::string& name) const;
        std::string LayerToName(int layer) const;

        nlohmann::json ToJson() const;
        void FromJson(const nlohmann::json& json);
    };
} // quark::physics

#endif // __ENGINE_PHYSICS_LAYERS_H__
